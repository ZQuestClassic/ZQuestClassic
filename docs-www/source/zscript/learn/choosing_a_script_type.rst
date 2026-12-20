Choosing a script type
======================

The type of a script decides what it runs on, when it runs, and where you attach it in the
editor. This table lists the common ones. For every detail, see
:doc:`/zscript/lang/script_types`.

Every script must also be in a slot before the quest can use it: see :ref:`learn_slots`.

.. list-table::
	:header-rows: 1
	:widths: 15 30 30 25

	* - Type
	  - Runs
	  - Attach it in the editor
	  - Good for
	* - ``global``
	  - Depends on the slot. ``Active`` runs for the whole game, ``Init`` once when a save file is
	    made, and there are slots for loading, saving, quitting, and more.
	  - Only in a slot, on the ``Global`` tab. ``Smart Assign`` puts a script in the slot with
	    the same name, like ``global script Active``.
	  - Rules for the whole quest, and drawing on every screen.
	* - ``hero``
	  - Depends on the slot. ``Active`` runs for the whole game, and ``onDeath`` when the Hero dies.
	  - Only in a slot, on the ``Hero`` tab. ``Smart Assign`` puts a script in the slot with the
	    same name, like ``hero script Active``. If your quest also has a ``global script Active``,
	    use another name, like ``HeroActive``, and put it in the slot yourself, as in :doc:`dash`.
	  - New moves and abilities.
	* - ``ffc``
	  - While the Hero is on the FFC's screen.
	  - FFC Editor (right-click a screen, then ``Edit New FFC``), ``Script`` tab.
	  - Things on one screen: puzzles, moving objects, cutscenes.
	* - ``screendata``
	  - While the Hero is on the screen.
	  - ``Screen > Screen Data``, ``Script`` tab.
	  - Changes to one screen.
	* - ``combodata``
	  - For each combo on the screen that has the script.
	  - Combo Editor, ``Script`` tab.
	  - Special ground and objects that you place like any combo.
	* - ``npc``
	  - While the enemy is alive.
	  - Enemy Editor (``Quest > Enemies``), ``Scripts`` tab.
	  - New enemy behavior.
	* - ``itemdata``
	  - When the Hero uses the item (Action script), or picks it up (Pickup script, for one
	    frame).
	  - Item Editor (``Quest > Items``), ``Scripts`` tab.
	  - New items.
	* - ``itemsprite``
	  - While the item lies on the ground.
	  - Item Editor, ``Scripts`` tab, ``Sprite Script Setup``.
	  - Items that move or react before they're picked up.
	* - ``lweapon``
	  - While one of the Hero's weapons exists.
	  - Item Editor, ``Data`` tab, ``Action`` tab, ``Weapon Data``, ``Script`` tab.
	  - Weapons that fly or hit in new ways.
	* - ``eweapon``
	  - While an enemy's weapon exists.
	  - Enemy Editor, ``Attack`` tab, ``Weapon Data``, ``Script`` tab.
	  - Enemy attacks.
	* - ``dmapdata``
	  - While the Hero is on the DMap (and more, for subscreen and map scripts).
	  - DMap Editor (``Quest > DMaps``), ``Scripts`` tab.
	  - Rules for one area, like a dungeon.
	* - ``generic``
	  - When started: from the beginning of the game if ``Run from Start`` is checked, or
	    when another script starts it.
	  - ``Quest > Init Data``, ``GenScript`` tab.
	  - Background systems that aren't tied to anything. See :doc:`enemy_bounty`.

Inside ``run()``, ``this`` is the object the script runs on, like the FFC, the enemy, the
item's data or the weapon. Global and Hero scripts have no ``this``.
