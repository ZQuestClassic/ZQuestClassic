Sword stab
==========

Press a button to stab with a sword. ZQuest Classic already has swords, so this one is
simple. It shows how a script can create a weapon that hurts enemies.

.. zscript::
	:file: /../../tests/scripts/tutorial/sword_stab.zs
	:playground:

Try it
------

Save the script as ``scripts/sword_stab.zs``, and add ``#include "sword_stab.zs"`` to
``entry.zs``. Compile, and assign ``HeroSwordStab`` to the Hero's ``Active`` slot, as in
:doc:`dash`. Add an enemy to a screen with ``Screen > Enemies``, then test the quest there, and
press Ex1 next to the enemy.

The Hero has only one ``Active`` slot, so this replaces ``HeroDash``. To have both moves, copy
``Dash()``, ``Stab()`` and the constants they use into one hero script, and in its ``run()`` loop
check both ``Ex1`` and ``Ex2``, calling the matching function.

Read more
---------

:ref:`lweapon<classes_lweapon>` lists what a weapon can do. :doc:`coming_from_other_languages`
explains why a pointer can become invalid, and what happens if a script uses one anyway.

Try changing it
---------------

* Use the Wooden Sword's damage instead of a constant. See
  :ref:`itemdata<classes_itemdata>` and ``Game->LoadItemData()``.
* Make the sword fly forward like a sword beam. Set its ``Step`` (in hundredths of a pixel per
  frame, so ``200`` is 2 pixels per frame). Then stop moving it along with the Hero, and don't
  remove it at the end.
* Show the Hero stabbing too. Before the loop, set ``Hero->ScriptTile`` to
  ``Hero->GetOriginalTile(1, dir) + Hero->TileMod``. The ``1`` means the Hero's stabbing sprites,
  and ``TileMod`` accounts for items that change how the Hero looks, like a shield. After the
  loop, set ``Hero->ScriptTile`` back to ``-1``. Also change the ``return`` in the loop to
  ``break``, so the Hero always goes back to normal.
