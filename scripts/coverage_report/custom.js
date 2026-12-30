
/* From here on: scripts/coverage_report/custom.js */

(function() {
  'use strict';

  var REPO = 'https://github.com/ZQuestClassic/ZQuestClassic';

  // Links each line of a source page to GitHub, with one link that moves to the hovered
  // line. A link per line would add tens of thousands of elements to the largest files.
  function initLineLinks() {
    var table = document.querySelector('.source-table');
    var current = document.querySelector('.breadcrumb .current');
    var info = window.ZC_COVERAGE;
    if (!table || !current || !info) return;

    var file = 'src/' + current.title;
    // The generated parser isn't in the repo.
    if (info.untracked.indexOf(file) !== -1) return;
    var url = REPO + '/blob/' + info.commit + '/' + file.split('/').map(encodeURIComponent).join('/');

    var fileLink = document.createElement('a');
    fileLink.className = 'btn btn-sm';
    fileLink.textContent = 'GitHub';
    fileLink.title = 'Open this file on GitHub (or hover over a line, for a link to it)';
    fileLink.href = url;
    document.querySelector('.source-column-filters').appendChild(fileLink);

    var lineLink = document.createElement('a');
    lineLink.className = 'zc-line-link';
    lineLink.textContent = '\u2197';
    table.addEventListener('mouseover', function(e) {
      var row = e.target.closest('.source-line');
      if (!row || row.contains(lineLink)) return;
      var cell = row.querySelector('.col-lineno');
      var line = cell.querySelector('a[id]').textContent.trim();
      lineLink.href = url + '#L' + line;
      lineLink.title = 'Open line ' + line + ' on GitHub';
      cell.appendChild(lineLink);
    });
  }

  function svg(name, attributes, parent) {
    var el = document.createElementNS('http://www.w3.org/2000/svg', name);
    for (var key in attributes) el.setAttribute(key, attributes[key]);
    if (parent) parent.appendChild(el);
    return el;
  }

  // The percentages of every report so far. The data is in the page (see
  // scripts/add_coverage_data.py), as [date, percent of all lines, percent without the GUI].
  function initHistoryChart() {
    var container = document.querySelector('.zc-chart');
    var data = document.getElementById('zc-history');
    if (!container || !data) return;

    var points = JSON.parse(data.textContent).map(function(p) {
      return { time: Date.parse(p[0].replace(' ', 'T') + 'Z'), date: p[0].slice(0, 10), values: [p[1], p[2]] };
    });
    if (points.length < 2) return;

    var series = [
      { name: 'All code', color: 'var(--series-1)' },
      { name: 'Without the GUI', color: 'var(--series-2)' },
    ];
    var tooltip = document.createElement('div');
    tooltip.className = 'zc-tooltip';

    function draw() {
      container.textContent = '';
      var width = container.clientWidth, height = container.clientHeight;
      var left = 40, right = width - 150, top = 8, bottom = height - 22;
      var first = points[0].time, last = points[points.length - 1].time;
      var all = [].concat.apply([], points.map(function(p) { return p.values; }));
      var low = Math.floor(Math.min.apply(null, all) / 10) * 10;
      var high = Math.ceil(Math.max.apply(null, all) / 10) * 10;
      var x = function(time) { return left + (right - left) * (time - first) / (last - first); };
      var y = function(value) { return bottom - (bottom - top) * (value - low) / (high - low); };

      var root = svg('svg', { role: 'img', 'aria-label': 'Line coverage of every report so far' }, container);
      var step = high - low > 40 ? 20 : 10;
      for (var value = low; value <= high; value += step) {
        svg('line', { 'class': 'zc-grid', x1: left, x2: right, y1: y(value), y2: y(value) }, root);
        svg('text', { x: left - 8, y: y(value) + 4, 'text-anchor': 'end' }, root).textContent = value + '%';
      }
      for (var year = new Date(first).getUTCFullYear() + 1; Date.UTC(year, 0) <= last; year++) {
        svg('text', { x: x(Date.UTC(year, 0)), y: height - 4, 'text-anchor': 'middle' }, root).textContent = year;
      }

      series.forEach(function(s, i) {
        var line = points.map(function(p) { return x(p.time).toFixed(1) + ',' + y(p.values[i]).toFixed(1); });
        svg('polyline', { 'class': 'zc-line', points: line.join(' '), style: 'stroke:' + s.color }, root);
        var end = points[points.length - 1].values[i];
        svg('text', { x: right + 8, y: y(end) + 4 }, root).textContent = s.name + ' ' + end.toFixed(1) + '%';
      });

      var crosshair = svg('line', { 'class': 'zc-crosshair', y1: top, y2: bottom }, root);
      container.appendChild(tooltip);

      root.onpointermove = function(e) {
        var mouse = e.clientX - container.getBoundingClientRect().left;
        var nearest = points.reduce(function(a, b) {
          return Math.abs(x(b.time) - mouse) < Math.abs(x(a.time) - mouse) ? b : a;
        });
        var at = x(nearest.time);
        crosshair.setAttribute('x1', at);
        crosshair.setAttribute('x2', at);
        crosshair.style.visibility = 'visible';

        tooltip.textContent = nearest.date;
        series.forEach(function(s, i) {
          var row = document.createElement('div');
          var key = document.createElement('span');
          key.className = 'zc-key';
          key.style.background = s.color;
          var number = document.createElement('strong');
          number.textContent = nearest.values[i].toFixed(2) + '%';
          row.append(key, number, ' ' + s.name);
          tooltip.appendChild(row);
        });
        tooltip.style.display = 'block';
        var fits = at + 12 + tooltip.offsetWidth <= width;
        tooltip.style.left = (fits ? at + 12 : at - 12 - tooltip.offsetWidth) + 'px';
      };
      root.onpointerleave = function() {
        crosshair.style.visibility = 'hidden';
        tooltip.style.display = 'none';
      };
    }

    new ResizeObserver(draw).observe(container);
  }

  document.addEventListener('DOMContentLoaded', function() {
    initLineLinks();
    initHistoryChart();
  });
})();
