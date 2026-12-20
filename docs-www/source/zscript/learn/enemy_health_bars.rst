Enemy health bars
=================

Draws a health bar above every enemy on the screen, from a global script that runs for the
whole game.

.. zscript::
	:file: /../../tests/scripts/tutorial/enemy_health_bars.zs
	:playground:

Try it
------

Save the script as ``scripts/enemy_health_bars.zs``, add ``#include "enemy_health_bars.zs"`` to
``entry.zs``, then compile and press ``Smart Assign``. Because the script is named ``Active``,
it goes into the global ``Active`` slot automatically. Test the quest on a screen with enemies
(``Screen > Enemies``), and hit one. Use a sword if the Hero has one, or the script from
:doc:`sword_stab`.

A quest has only one global ``Active`` script. To use this with another one, combine both
into one script.

Read more
---------

See :doc:`/zscript/lang/script_types` (global scripts), :doc:`/zscript/lang/frame_timings`
(``Waitdraw()``), :ref:`npcdata<classes_npcdata>`, and :ref:`Screen<globals_screen>` for the other
drawing functions.

Try changing it
---------------

* Make the bar red when the enemy has less than a third of its HP left.
* Only draw the bar after the enemy has been hit once.
