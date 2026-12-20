Your first script
=================

This page adds a small script to a quest, and explains how it runs. Create a new
quest in the ZQuest Classic editor (or use an existing one).

The script
----------

.. zscript::
	:file: /../../tests/scripts/tutorial/hello_world.zs
	:playground:

This is an ``ffc script``. It runs on an FFC (a "freeform combo"), an object you can place
anywhere on a screen. The engine runs it when the Hero enters the screen. It prints a line to
the console once, then draws "Hello, world!" on the screen every frame.

Add it to your quest
--------------------

If you use 2.55, some steps on these pages are different. See :ref:`2.55<learn_255>`.

#. In the editor, open ``ZScript > Compile ZScript...`` and press ``Edit``. This opens the
   script buffer, the text that gets compiled. Paste the script in, and press ``OK``.
#. Press ``Compile``. When it finishes, press ``Smart Assign``. This puts the script in the
   first empty FFC script slot. A quest can only use scripts that are in a slot (see
   :ref:`learn_slots`).
#. In the screen editor area (where you place combos), right-click where you want the FFC
   to be on the screen and choose ``Edit New FFC``.
#. In the FFC Editor, click the combo square (on the left, below the position and
   speed fields) and pick any combo except combo 0 (an FFC that uses combo 0 doesn't
   run its script). Then on the ``Script`` tab, press ``Script Setup``, choose ``HelloWorld``
   as the script, and press ``OK`` until you're looking at the screen editor again.
#. Test the quest with ``Quest > Test``. The ``Test Quest`` dialog starts on the screen
   you're editing, so just press ``Test``.

You should see "Hello, world!" near the top of the screen.

When you change the script, press ``Compile`` again, then ``Smart Assign``. The scripts that
already have slots are updated in place. Try adding more exclamation marks and recompiling the
script.

To see the line the script printed, open the player's system menu (press Esc, or click the
mouse) and choose ``ZC > Show Console``. The console shows everything that scripts print, and any
errors they run into. Keep it open while you work on a script.

.. _learn_how_a_script_runs:

How a script runs
-----------------

* Every script has a **type**, which decides what it runs on and when it starts. An
  ``ffc script`` runs on an FFC, a ``hero script`` on the Hero, an ``npc script`` on an enemy,
  and so on. See :doc:`/zscript/lang/script_types` for the full list.
* The engine starts a script by calling its ``run()`` function. When ``run()`` returns, the
  script is done.
* A script that keeps doing something loops forever, and calls ``Waitframe()`` once per pass
  through the loop. ``Waitframe()`` pauses the script until the next frame (the game runs at
  60 frames per second), and the script then carries on from where it was. A loop that never
  calls a ``Wait`` function would freeze the game.
* Objects like the Hero, the screen and the FFC the script runs on have variables and
  functions of their own, which you use with ``->``: ``Hero->X``, ``Screen->DrawString(...)``,
  ``this->Y``. ``this`` is the object the script runs on, which in this first example is the FFC.
* Drawings made by scripts last for one frame, so a script must draw again every frame to keep
  something on the screen.

.. _learn_when_something_goes_wrong:

When something goes wrong
-------------------------

If the script doesn't compile, the compile dialog lists each error with the line it's on.

If it compiles but does the wrong thing, check the console first. Most mistakes at runtime, like
using an enemy that is gone, print an error there instead of stopping the game. You can also add
``printf()`` calls to print the values of variables.

.. _learn_debugger:

Using the debugger
------------------

The debugger :since:`3.0` pauses a script while it runs, so you can see which line it is on and
what its variables hold. Try it on the Hello World script:

#. While testing the quest, choose ``Debug > Open debugger...`` in the player's system menu. The
   debugger opens in its own window.
#. Press F6 to pause. Under ``Scripts``, click ``HelloWorld`` to show its code.
#. Click to the left of the line number of the ``Screen->DrawString(...)`` line. This adds a
   breakpoint, shown as a red dot. The script pauses each time it reaches that line.
#. Press F5 to continue. The script pauses at the breakpoint on the next frame.
#. Press F10 to run one line at a time. While a script is paused, ``Variables`` shows the values
   of its variables. To see any other value, type it in the box at the bottom, like ``Hero->X``.
#. Click the red dot to remove the breakpoint, and press F5 to let the game run again.

To find the cause of an error, check ``on error`` under ``Breakpoints``. The script then pauses
where the error happens. See :ref:`debugger<debugger>` for everything else it can do.

Next, :doc:`script_files` moves this script into a file, which is how you'll add every script
that comes later in this guide.
