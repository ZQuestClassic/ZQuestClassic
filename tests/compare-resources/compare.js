const tracksEl = find('.snapshot-tracks');
const frameViewEl = find('.frame-view');
const titleEl = find('.replay-title');

/**
 * @typedef ReplayTestResults
 * @property {string} runs_on
 * @property {string} arch
 * @property {boolean} ci
 * @property {number=} workflow_run_id
 * @property {string=} git_ref
 * @property {string} zc_version
 * @property {string} time
 * @property {RunResult[]} runs Note: this differs from the Python type. We only have a single set of runs, not one for each attempt.
 */

/**
 * @typedef RunResult
 * @property {string} name
 * @property {string} directory
 * @property {boolean} success
 * @property {number=} exit_code
 * @property {string=} duration
 * @property {string} fps
 * @property {string} frame
 * @property {number} failing_frame
 * @property {number} unexpected_gfx_frames
 * @property {number} unexpected_gfx_segments
 * @property {number} unexpected_gfx_segments_limited
 * @property {Array<{path: string, frame: number, unexpected: boolean, hash: string}>} snapshots
 * @property {string=} rng_diff_command
 */

// `__TEST_RUNS__` has been defined by the python generation script.
/** @type {ReplayTestResults[]} */
const testRuns = __TEST_RUNS__;

/** @type {Array<RunResult & {source: string}>} */
let tracks = [];
/** @type {Array<{frame: number, snapshots: Array<{url: string, frame: number, unexpected: boolean}>, tracks: number[]}>} */
let trackFrames = [];
/** @type {Array<{start: number, end: number}>} */
let segments = [];
let frameViewFrameIndex = -1;
let frameViewTrackIndex = -1;
let trackViewDirty = false;

/**
 * @param {string} query
 * @param {HTMLElement=} rootEl 
 * @return {HTMLElement}
 */
function find(query, rootEl = document.documentElement) {
    const el = rootEl.querySelector(query);
    if (!el) throw new Error(`missing element ${query}`);
    return el;
}

/**
 * @param {string} query
 * @param {HTMLElement=} rootEl 
 * @return {HTMLElement[]}
 */
function findAll(query, rootEl = document.documentElement) {
    return [...rootEl.querySelectorAll(query)];
}

function setTitle(title) {
    titleEl.textContent = title;
}

function getOptions() {
    return {
        replay: find('.select__replays select').value,
        segment: Number(find('.select__segments select').value) || 0,
        showOnlyUnexpectedFrames: find('.label__expected-filter input').checked,
        showDiff: find('.label__diff input').checked,
    };
}

function showOptions(view) {
    for (let el of findAll('.toolbar__options > *')) {
        const forView = el.dataset['view'];
        if (forView !== undefined) el.classList.toggle('hidden', view !== forView);
    }
}

function findNextFrame(delta) {
    const currentIndex = trackFrames.findIndex(f => f.frame === frameViewFrameIndex);
    const nextIndex = currentIndex + delta;
    if (nextIndex < 0 || nextIndex >= trackFrames.length) return -1;

    return trackFrames[nextIndex].frame;
}

const observer = new IntersectionObserver((entries) => {
    const options = getOptions();
    for (const entry of entries) {
        if (!entry.isIntersecting) continue;

        // Without this, lazy images won't load on the left when scrolling until the leftmost
        // pixel is visible. Seems like a browser bug.
        for (const imgEl of findAll('img', entry.target)) {
            imgEl.loading = 'eager';
        }

        const frameIndex = Number(entry.target.dataset.frame);
        const trackFrameEls = findAll('.track-frame-present, .track-frame-missing', entry.target);

        if (options.showDiff) {
            for (let i = 0; i < tracks.length; i++) {
                const baselineIndex = tracks[i].baselineIndex;
                if (i === baselineIndex) continue;

                (async function () {
                    const [img1, img2] = await Promise.all([
                        loadImageFromTrack(frameIndex, baselineIndex),
                        loadImageFromTrack(frameIndex, i),
                    ]);

                    if (!img1 || !img2) {
                        return;
                    }

                    const diffImg = await getDiffImage(img1, img2);
                    diffImg.classList.add('track-frame__image');
                    trackFrameEls[i].innerHTML = '';
                    trackFrameEls[i].append(diffImg);
                })();
            }
        }
    }
}, {
    root: null,
    rootMargin: '0px',
    threshold: 0
});

function init() {
    console.log({ testRuns });
    for (const testResults of testRuns) {
        // We only have a single set of runs for each test replay.
        testResults.runs = testResults.runs[0];
    }

    function onToggleUnexpectedFilter() {
        renderTracks(getOptions());
    }

    function onToggleDiff(value) {
        if (value !== undefined) find('.label__diff input').checked = value;
        if (frameViewFrameIndex !== -1) {
            showFrameView(frameViewFrameIndex, frameViewTrackIndex, getOptions());
            trackViewDirty = true;
        } else {
            renderTracks(getOptions());
        }
    }

    function onSwitchTrack(delta) {
        let nextTrackIndex = frameViewTrackIndex + delta;
        if (nextTrackIndex < 0) nextTrackIndex = tracks.length - 1;
        if (nextTrackIndex >= tracks.length) nextTrackIndex = 0;
        showFrameView(frameViewFrameIndex, nextTrackIndex, getOptions());
    }

    function onSwitchFrame(delta) {
        const nextFrameIndex = findNextFrame(delta);
        if (nextFrameIndex === -1) return;

        showFrameView(nextFrameIndex, frameViewTrackIndex, getOptions());
    }

    find('.label__expected-filter input').addEventListener('change', onToggleUnexpectedFilter);
    find('.label__diff input').addEventListener('change', () => onToggleDiff());

    document.addEventListener('keypress', (e) => {
        if (frameViewFrameIndex !== -1) {
            if (e.key === ',') {
                onSwitchTrack(-1);
            }
            if (e.key === '.') {
                onSwitchTrack(1);
            }
        }

        if (e.key === 'd') {
            onToggleDiff(!find('.label__diff input').checked);
        }
    });

    document.addEventListener('keydown', (e) => {
        if (frameViewFrameIndex !== -1) {
            if (e.code === 'ArrowLeft') {
                onSwitchFrame(-1);
            }
            if (e.code === 'ArrowRight') {
                onSwitchFrame(1);
            }
            if (e.code === 'ArrowUp') {
                onSwitchTrack(-1);
            }
            if (e.code === 'ArrowDown') {
                onSwitchTrack(1);
            }
            if (e.code === 'Escape') {
                hideFrameView();
            }
        }
    });

    tracksEl.addEventListener('click', (e) => {
        if (!e.target.classList.contains('track-frame__image')) return;

        const containerEl = e.target.closest('.track-frame-container');
        const trackFrameEl = e.target.closest('.track-frame');
        const frameIndex = Number(containerEl.dataset['frame']);
        const trackIndex = Number(trackFrameEl.dataset['track']);
        showFrameView(frameIndex, trackIndex, getOptions());
    });

    find('.frame-view').addEventListener('click', () => {
        hideFrameView();
    });

    // Group the replays by quest title. Results from before titles were recorded
    // (e.g. an older baseline) have none, so take the title from whichever run
    // has one, and fall back to the replay's folder.
    const titles = new Map();
    for (const run of testRuns.flatMap(r => r.runs)) {
        if (!titles.has(run.name) || (!titles.get(run.name) && run.qst_title)) {
            titles.set(run.name, run.qst_title);
        }
    }
    const groups = new Map();
    for (const [name, title] of titles) {
        const slash = name.lastIndexOf('/');
        const label = title || (slash === -1 ? '(no quest title)' : name.slice(0, slash));
        if (!groups.has(label)) groups.set(label, []);
        groups.get(label).push(name);
    }
    const selectEl = find('.select__replays select');
    for (const [label, names] of groups) {
        const groupEl = document.createElement('optgroup');
        groupEl.label = label;
        for (const name of names) {
            const el = document.createElement('option');
            el.value = name;
            // The group header names the quest, so the file name is enough.
            el.textContent = name.slice(name.lastIndexOf('/') + 1);
            groupEl.append(el);
        }
        selectEl.append(groupEl);
    }

    selectEl.addEventListener('change', () => renderTracks(getOptions()));
    renderTracks(getOptions());

    const segmentsEl = find('.select__segments select');
    segmentsEl.addEventListener('change', () => {
        const options = getOptions();
        scrollToSegment(options.segment);
    });
}

/**
 * @param {ReturnType<typeof getOptions>} options
 */
function renderTracks(options) {
    trackViewDirty = false;
    showOptions('tracks');

    tracks = [];
    // Test runs can say that they are a baseline, and then there may be one per platform.
    // Otherwise the first test run is the baseline.
    const hasMarkedBaselines = testRuns.some(testResults => testResults.is_baseline);
    for (const testResults of testRuns) {
        for (const run of testResults.runs) {
            if (run.name === options.replay) {
                tracks.push({
                    source: testResults.label,
                    platform: `${testResults.runs_on} ${testResults.arch}`,
                    isBaseline: hasMarkedBaselines ? !!testResults.is_baseline : testResults === testRuns[0],
                    ...run,
                });
            }
        }
    }
    console.log({ tracks });

    tracksEl.textContent = '';
    tracksEl.classList.remove('hidden');
    frameViewEl.classList.add('hidden');
    setTitle(options.replay);

    // A run that failed without producing any snapshots failed on something
    // other than a graphics check (e.g. a non-graphical step/comment assertion,
    // or a crash). There's no frame to render for it, so pull these out and
    // surface them as a note above the tracks instead of crashing the
    // frame-by-frame logic below.
    for (const el of findAll('.non-graphical-failure, .stderr-section, .rng-diff-section')) el.remove();
    const allRuns = tracks;
    const nonGraphicalFailures = tracks.filter(t => !(t.snapshots && t.snapshots.length) && !t.success);
    tracks = tracks.filter(t => t.snapshots && t.snapshots.length > 0);
    // What each track is diffed against: its platform's baseline, or else the first baseline.
    for (const track of tracks) {
        let index = tracks.findIndex(t => t.isBaseline && t.platform === track.platform);
        if (index === -1) index = tracks.findIndex(t => t.isBaseline);
        track.baselineIndex = Math.max(index, 0);
    }
    if (nonGraphicalFailures.length) {
        const noteEl = createNonGraphicalFailureNote(nonGraphicalFailures);
        tracksEl.parentElement.insertBefore(noteEl, tracksEl);
    }

    // For a failure the snapshots can't show, how to find where it starts to play differently.
    const rngDiffEl = createRngDiffSection(allRuns);
    if (rngDiffEl) tracksEl.parentElement.insertBefore(rngDiffEl, tracksEl);

    // Show each run's stderr (e.g. an assertion message) below the tracks.
    const stderrEl = createStderrSection(allRuns);
    if (stderrEl) tracksEl.parentElement.insertBefore(stderrEl, tracksEl.nextSibling);

    if (tracks.length === 0) {
        // No graphical tracks to compare. The note above (if any) explains why.
        segments = [];
        if (!nonGraphicalFailures.length) {
            const messageEl = document.createElement('div');
            messageEl.className = 'no-differences';
            messageEl.textContent = 'No graphical differences for this replay - check for comment differences';
            tracksEl.append(messageEl);
        }
        find('.select__segments select').innerHTML = '';
        return;
    }

    let minFrame = tracks[0].snapshots[0].frame;
    let maxFrame = tracks[0].snapshots[0].frame;
    for (const track of tracks) {
        minFrame = Math.min(minFrame, track.snapshots[track.snapshots.length - 1].frame);
        maxFrame = Math.max(maxFrame, track.snapshots[track.snapshots.length - 1].frame);
    }

    const trackIndicies = [];
    for (const _ of tracks) {
        trackIndicies.push(0);
    }

    trackFrames = [];

    let frame = -1;
    while (frame <= maxFrame) {
        let nextFrame = Number.POSITIVE_INFINITY;
        for (let i = 0; i < tracks.length; i++) {
            if (trackIndicies[i] >= tracks[i].snapshots.length) continue;

            if (nextFrame > tracks[i].snapshots[trackIndicies[i]].frame) {
                nextFrame = tracks[i].snapshots[trackIndicies[i]].frame;
            }
        }

        if (!Number.isFinite(nextFrame)) break;

        // At least one track has a snapshot for this frame.
        frame = nextFrame;

        trackFrames.push({ frame, snapshots: [], tracks: [] });

        for (let i = 0; i < tracks.length; i++) {
            if (trackIndicies[i] === tracks[i].snapshots.length) continue;

            if (tracks[i].snapshots[trackIndicies[i]].frame === nextFrame) {
                trackFrames[trackFrames.length - 1].snapshots.push(tracks[i].snapshots[trackIndicies[i]]);
                trackFrames[trackFrames.length - 1].tracks.push(i);
            }
        }

        // Increment track indicies.
        for (let i = 0; i < tracks.length; i++) {
            if (trackIndicies[i] === tracks[i].snapshots.length) continue;

            if (tracks[i].snapshots[trackIndicies[i]].frame === nextFrame) {
                trackIndicies[i] += 1;
            }
        }
    }

    // Render track sources.
    {
        const containerEl = document.createElement('div');
        containerEl.className = 'track-frame-container';
        tracksEl.append(containerEl);
        for (const track of tracks) {
            let el = document.createElement('div');
            el.className = 'track-frame--source';
            el.innerHTML = '&nbsp;';
            containerEl.append(el);

            el = document.createElement('div');
            el.className = 'track-frame track-frame--source';
            el.innerHTML = track.source.split(' ').join('<br>');
            // A run that reported a failing frame yet still succeeded was
            // allowlisted as a known failure (see _is_known_failure_test). Its
            // "unexpected" frames are a sanctioned difference, not a regression,
            // so mark it clearly to avoid it reading as a real failure.
            if (track.success && track.failing_frame != null) {
                const badge = document.createElement('div');
                badge.className = 'known-failure-badge';
                badge.textContent = '⚠ known failure (passed)';
                badge.title = 'This run reported graphics failures but is allowlisted as a known failure, so it passed. Its frames are flagged unexpected but are not a regression, and it has no baseline to compare against.';
                el.append(badge);
            }
            containerEl.append(el);
        }
    }

    if (options.showOnlyUnexpectedFrames) {
        trackFrames = trackFrames.filter(trackFrame => {
            if (tracks.length === 1) return trackFrame.snapshots[0].unexpected;

            // Only frames that a run actually failed on. A run also saves frames that matched, for
            // context (e.g. the last ones that changed before a failure) - those aren't failures
            // even when the baseline has no image to show for them.
            return trackFrame.snapshots.some((snapshot, i) =>
                snapshot.unexpected && !tracks[trackFrame.tracks[i]].isBaseline);
        });
    }

    // Nothing to show (e.g. the replay only differs by comment/step metadata, which
    // produces no unexpected graphical frames). Show a message instead of crashing on
    // the empty-segments logic below.
    if (trackFrames.length === 0) {
        segments = [];
        tracksEl.textContent = '';
        const messageEl = document.createElement('div');
        messageEl.className = 'no-differences';
        messageEl.textContent = 'No graphical differences for this replay - check for comment differences';
        tracksEl.append(messageEl);
        find('.select__segments select').innerHTML = '';
        return;
    }

    segments = [];
    let startSegment = true;

    for (let i = 0; i < trackFrames.length; i++) {
        const trackFrame = trackFrames[i];

        if (startSegment) {
            segments.push({start: i, end: null});
            startSegment = false;
        }

        const containerEl = document.createElement('div');
        containerEl.className = 'track-frame-container';
        containerEl.dataset['frame'] = trackFrame.frame;
        containerEl.innerHTML = `<div class='track-frame-number'>${trackFrame.frame}</div>`;
        tracksEl.append(containerEl);
        observer.observe(containerEl);

        for (let j = 0; j < tracks.length; j++) {
            const index = trackFrame.tracks.indexOf(j);
            const snapshot = trackFrame.snapshots[index];
            const el = document.createElement('div');
            el.className = 'track-frame ' + (snapshot ? 'track-frame-present' : 'track-frame-missing');
            el.dataset['track'] = j;
            containerEl.append(el);

            if (snapshot) {
                el.innerHTML = `<img loading=lazy class='track-frame__image' src='${snapshot.path}'>`;
            }

            // A missing image already shows as an empty frame; only an actual failure is marked.
            const unexpected = !!snapshot?.unexpected;
            {
                const statusEl = document.createElement('div');
                statusEl.className = 'track-frame ' + (unexpected ? 'track-frame__unexpected' : 'track-frame__ok');
                containerEl.append(statusEl);
            }
            if (unexpected) {
                find('.track-frame-number', containerEl).classList.add('track-frame-number--unexpected')
            }
        }

        if (i + 1 < trackFrames.length && trackFrames[i].frame + 60 < trackFrames[i + 1].frame) {
            const el = document.createElement('div');
            el.className = 'track-frame-container track-frame-container--skip';
            el.innerHTML = '<div>.</div>';
            tracksEl.append(el);
            startSegment = true;
            segments[segments.length - 1].end = i;
        }
    }
    segments[segments.length - 1].end = trackFrames.length - 1;

    console.log({ trackFrames, segments });

    const segmentsEl = find('.select__segments select');
    segmentsEl.innerHTML = '';
    for (let i = 0; i < segments.length; i++) {
        const el = document.createElement('option');
        el.value = i;
        const {start, end} = segments[i];
        const length = trackFrames[end].frame - trackFrames[start].frame + 1;
        el.textContent = `Segment ${i + 1} Frame ${trackFrames[start].frame} length: ${length}`;
        segmentsEl.append(el);
    }
    segmentsEl.value = options.segment;
}

/**
 * Builds a note describing runs that failed without producing any frames to
 * compare (a non-graphical step assertion, or a crash).
 * @param {Array<RunResult & {source: string}>} failures
 * @return {HTMLElement}
 */
function createNonGraphicalFailureNote(failures) {
    const el = document.createElement('div');
    el.className = 'non-graphical-failure';

    const title = document.createElement('strong');
    title.textContent = '⚠ Failed without a graphical difference to show';
    el.append(title);

    const desc = document.createElement('div');
    desc.textContent = 'These runs failed a non-graphical check (e.g. a comment/step assertion) or crashed, so there are no frames to compare. The difference, if any, is in the replay step log - not the rendered image.';
    el.append(desc);

    const list = document.createElement('ul');
    const seen = new Set();
    for (const failure of failures) {
        const key = `${failure.source} :: ${failure.failing_frame}`;
        if (seen.has(key)) continue;
        seen.add(key);

        const item = document.createElement('li');
        item.textContent = failure.failing_frame != null ?
            `${failure.source} - frame ${failure.failing_frame}` :
            `${failure.source} - no failing frame (possible crash)`;
        list.append(item);
    }
    el.append(list);

    return el;
}

/**
 * Builds a section with the command to find where each run starts to play differently than
 * its baseline (see compare_replays.py), or null if no run has one.
 * @param {Array<RunResult & {source: string}>} runs
 * @return {HTMLElement|null}
 */
function createRngDiffSection(runs) {
    const commands = [...new Set(runs.map(run => run.rng_diff_command).filter(Boolean))];
    if (!commands.length) return null;

    const section = document.createElement('div');
    section.className = 'stderr-section rng-diff-section';

    const headingEl = document.createElement('div');
    headingEl.className = 'stderr-heading';
    headingEl.textContent = 'Find where it starts to play differently';
    section.append(headingEl);

    const desc = document.createElement('div');
    desc.textContent = 'The frames can\'t show where this replay started to play differently (ex: an rng desync). Run this locally, after replacing any <placeholder> with a build folder or release version. It reports the first frame where the two builds draw random numbers or move the hero differently, and the code behind each draw in that frame.';
    section.append(desc);

    for (const command of commands) {
        const pre = document.createElement('pre');
        pre.className = 'stderr-output';
        pre.textContent = command;
        section.append(pre);
    }

    return section;
}

/**
 * Builds a section showing each run's stderr (loaded from disk into the report),
 * or null if no run has any.
 * @param {Array<RunResult & {source: string}>} runs
 * @return {HTMLElement|null}
 */
function createStderrSection(runs) {
    const section = document.createElement('div');
    section.className = 'stderr-section';
    let any = false;

    function addGroup(heading, field) {
        const seen = new Set();
        const entries = runs.filter(run => {
            if (!run[field]) return false;
            const key = `${run.source} :: ${run[field]}`;
            if (seen.has(key)) return false;
            seen.add(key);
            return true;
        });
        if (!entries.length) return;
        any = true;

        const headingEl = document.createElement('div');
        headingEl.className = 'stderr-heading';
        headingEl.textContent = heading;
        section.append(headingEl);

        for (const run of entries) {
            const label = document.createElement('div');
            label.className = 'stderr-source';
            label.textContent = run.source;
            section.append(label);

            const pre = document.createElement('pre');
            pre.className = 'stderr-output';
            pre.textContent = run[field];
            section.append(pre);
        }
    }

    addGroup('stderr', 'stderr');
    addGroup('roundtrip', 'roundtrip');

    return any ? section : null;
}

function scrollToSegment(index) {
    const selectedSegmentFrame = trackFrames[segments[index].start].frame;
    find(`.track-frame-container[data-frame="${selectedSegmentFrame}"]`).scrollIntoView({inline: 'start'});
}

async function loadImageFromTrack(frameIndex, trackIndex) {
    const track = tracks[trackIndex];
    const snapshot = track.snapshots.find(s => s.frame === frameIndex);
    if (!snapshot) return;

    return new Promise((resolve) => {
        const img = document.createElement('img');
        img.dataset['frame'] = frameIndex;
        img.dataset['track'] = trackIndex;
        img.addEventListener('load', () => resolve(img));
        img.src = snapshot.path;
        if (img.complete) resolve(img);
    });
}

const blobUrlPromiseCache = new Map();
async function getDiffImage(img1, img2) {
    function getImgData(img) {
        const canvas = document.createElement('canvas');
        const context = canvas.getContext('2d');
        canvas.width = img.width;
        canvas.height = img.height;
        context.drawImage(img, 0, 0);
        return context.getImageData(0, 0, img.width, img.height);
    }

    async function getBlobUrlFromImageData(imgData) {
        const canvas = document.createElement('canvas');
        const ctx = canvas.getContext('2d');
        canvas.width = imgData.width;
        canvas.height = imgData.height;
        ctx.putImageData(imgData, 0, 0);
        const blob = await new Promise(resolve => canvas.toBlob(resolve));
        return URL.createObjectURL(blob);
    }

    const key = [new URL(img1.src).pathname, new URL(img2.src).pathname].join(';');
    let blobUrlPromise = blobUrlPromiseCache.get(key);
    if (!blobUrlPromise) {
        const imgData1 = getImgData(img1);
        const imgData2 = getImgData(img2);
        const diffImgData = getImgData(new Image(imgData1.width, imgData2.height));
        pixelmatch(imgData1.data, imgData2.data, diffImgData.data, imgData1.width, imgData1.height, { threshold: 0 });
        blobUrlPromise = getBlobUrlFromImageData(diffImgData);
        blobUrlPromiseCache.set(key, blobUrlPromise);
    }

    const diffImg = document.createElement('img');
    diffImg.src = await blobUrlPromise;
    diffImg.classList = 'diff-image';
    return diffImg;
}

/**
 * @param {number} frameIndex
 * @param {number} trackIndex
 * @param {ReturnType<typeof getOptions>} options
 */
async function showFrameView(frameIndex, trackIndex, options) {
    showOptions('frame');

    const selectedImg = await loadImageFromTrack(frameIndex, trackIndex);

    if (frameViewFrameIndex !== frameIndex) {
        frameViewFrameIndex = frameIndex;
        frameViewEl.innerHTML = '';

        // Only wait for the current track, but preload the rest.
        tracks.forEach((_, i) => loadImageFromTrack(frameIndex, i));

        // Also preload the neighboring frames.
        const prevFrame = findNextFrame(-1);
        if (prevFrame !== -1) tracks.forEach((_, i) => loadImageFromTrack(prevFrame, i));
        const nextFrame = findNextFrame(1);
        if (nextFrame !== -1) tracks.forEach((_, i) => loadImageFromTrack(nextFrame, i));
    }

    frameViewTrackIndex = trackIndex;

    if (selectedImg) frameViewEl.append(selectedImg);
    tracksEl.classList.add('hidden');
    for (const el of findAll('.non-graphical-failure, .stderr-section')) el.classList.add('hidden');
    frameViewEl.classList.remove('hidden');

    const parts = [
        options.replay,
        frameViewFrameIndex,
        tracks[frameViewTrackIndex].source,
        options.showDiff ? 'diff' : '',
    ];
    setTitle(parts.filter(Boolean).join(' - '));

    for (const img of findAll('img', frameViewEl)) {
        img.classList.add('hidden');
        if (img.classList.contains('diff-image')) img.remove();
    }

    if (options.showDiff) {
        const [img1, img2] = await Promise.all([
            loadImageFromTrack(frameIndex, tracks[trackIndex].baselineIndex),
            loadImageFromTrack(frameIndex, trackIndex),
        ]);

        if (!img1 || !img2) {
            setTitle(`${titleEl.textContent} (missing)`);
            return;
        }

        const diffImg = await getDiffImage(img1, img2);
        frameViewEl.append(diffImg);
    } else {
        if (selectedImg) {
            selectedImg.classList.remove('hidden');
        } else {
            setTitle(`${titleEl.textContent} (missing)`);
        }
    }
}

async function hideFrameView() {
    tracksEl.classList.remove('hidden');
    for (const el of findAll('.non-graphical-failure, .stderr-section')) el.classList.remove('hidden');
    frameViewEl.classList.add('hidden');
    frameViewFrameIndex = -1;
    frameViewTrackIndex = -1;
    setTitle(getOptions().replay);
    showOptions('tracks');
    if (trackViewDirty) renderTracks(getOptions());
}

init();
