Enemy bounty
============

Counts the enemies the Hero defeats over the whole game, and pays rupees for every 10. The
script runs in the background and wakes up only when an enemy dies.

.. zscript::
	:file: /../../tests/scripts/tutorial/enemy_bounty.zs
	:playground:

Try it
------

#. Save the script as ``scripts/enemy_bounty.zs``, and add ``#include "enemy_bounty.zs"`` to
   ``entry.zs``. Then compile and press ``Smart Assign``.
#. Open ``Quest > Init Data``, and go to the ``GenScript`` tab. Select ``EnemyBounty`` in the
   list, press ``Edit``, and check ``Run from Start``. Press ``OK`` until the dialogs close.
#. Add some enemies to a screen with ``Screen > Enemies``, test the quest there, and defeat them.
   Open the console (``ZC > Show Console``) to see the count.

``Run from Start`` takes effect when a new save file is made, which is what ``Quest > Test``
does.

What's new
----------

Generic scripts are described in :ref:`genericdata<classes_genericdata>`.

What generic scripts are for
	Once started, a generic script keeps running until it returns or is stopped, as the Hero goes
	from screen to screen. Use one for systems that aren't tied to a screen or an object, like
	this counter or a day and night cycle.

Changing what happens
	Some events also let the script change their outcome, like cancelling an enemy's death or
	changing how much damage a hit does. See ``Game->EventData[]`` in :ref:`Game<globals_game>`.

Try changing it
---------------

* Show the count on the screen. A generic script can't draw while it waits for an event, so
  draw it from another script, like the global ``Active`` script in :doc:`enemy_health_bars`.
  Any script can read a global variable.
* Make the Hero take half damage from enemies. The ``GENSCR_EVENT_HERO_HIT_2`` event, and
  ``GENEV_HEROHIT_DAMAGE`` in ``Game->EventData[]``, let a script change how much damage a hit
  does.
