Healing spring
==============

A combo that heals the Hero while they stand on it, a little at a time.

.. zscript::
	:file: /../../tests/scripts/tutorial/healing_spring.zs
	:playground:

Try it
------

#. Save the script as ``scripts/healing_spring.zs``, and add ``#include "healing_spring.zs"`` to
   ``entry.zs``. Then compile and press ``Smart Assign``.
#. Open the combo pages (``Quest > Graphics > Combos``). Pick a combo the Hero can walk on,
   with ``Type`` set to ``(None)``, like a plain floor tile. Use one your quest doesn't use yet,
   because the change applies everywhere that combo appears. Select it and press ``Edit`` (or
   right-click it and choose ``Edit``) to open the Combo Editor. On the ``Script`` tab, press
   ``Script Setup`` and choose ``HealingSpring``.
#. Place that combo on a screen, on layer 0. That is the base layer, where combos go unless
   you pick another layer. Then test the quest. Let an enemy hurt the Hero
   (``Screen > Enemies`` adds one to the screen), and stand on the combo.

Combo scripts run on layer 0 by default. To run them on other layers too, turn on the rules
named ``Combos Run Scripts on Layer #``, on the ``Script`` tab of
``ZScript > Quest Script Settings``.

What's new
----------

See :ref:`combodata<classes_combodata>` and :ref:`Hero<globals_hero>` for everything else these
objects can do.

``Audio->PlaySound()``
	Plays a sound effect from the quest's list (``Quest > Audio > SFX Data``). The ``SFX_``
	constants name the ones every new quest starts with. See :ref:`Audio<globals_audio>`.

Try changing it
---------------

* Also refill the Hero's magic.
* Make the spring dry up (change to another combo) after it has healed 3 hearts. ``this->Pos``
  is the combo's position as an index into ``Screen->ComboD[]``, which sets the combo at each
  position. See :ref:`Screen<globals_screen>`.
