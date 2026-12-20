Dash
====

Press a button to dash forward a short way. The Hero stops early if a wall is in the way.

.. zscript::
	:file: /../../tests/scripts/tutorial/dash.zs
	:playground:

Try it
------

This is a ``hero script``. It runs on the Hero, so there is nothing to place on a screen.

#. Save the script as ``scripts/dash.zs``, and add ``#include "dash.zs"`` to ``entry.zs``.
#. Compile, but press ``OK`` instead of ``Smart Assign``. This opens the slots dialog.
#. On the ``Hero`` tab, select ``HeroDash`` in the list on the right, select the ``Active``
   slot on the left, and press ``<<``. Then press ``OK``.
#. Test the quest, and press Ex2 to dash. To see or change which key is Ex2, open the player's
   system menu and choose ``Settings > Controls``.

The Hero's ``Active`` script runs from the start of the game until the game ends, so it suits
anything that should always be on, like new moves.

Read more
---------

See :ref:`Input<globals_input>`, :ref:`Hero<globals_hero>`, and :ref:`std.zh<lib_std>` (the
standard library, which most scripts include).

Try changing it
---------------

* Make the Hero invincible during the dash. Look for a variable in :ref:`Hero<globals_hero>`.
* Play a sound when the dash starts. See :ref:`Audio<globals_audio>`.
