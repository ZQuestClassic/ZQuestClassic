A simple enemy
==============

An enemy that wanders around and shoots fireballs at the Hero. The script does all the
moving and shooting itself.

.. zscript::
	:file: /../../tests/scripts/tutorial/simple_enemy.zs
	:playground:

Try it
------

#. Save the script as ``scripts/simple_enemy.zs``, and add ``#include "simple_enemy.zs"`` to
   ``entry.zs``. Then compile and press ``Smart Assign``.
#. Open ``Quest > Enemies`` and edit an enemy you don't use. In a new quest, the
   ``Octorok (L1, Slow)`` is fine for a test.
#. On the ``Basics`` tab, set ``Type`` to ``Other`` (not ``Other (Floating)``). Enemies of
   this type don't move or attack by themselves. Other types have their own movement, which
   would interfere with the script.
#. On the ``Scripts`` tab, press ``Script Setup`` and choose ``SimpleEnemy``.
#. Go to a screen, open ``Screen > Enemies``, and add the enemy. Then test the quest.

The enemy's HP, damage on touch, graphics and defenses all still come from the Enemy Editor.
The script only adds the movement and the attack.

Read more
---------

See :ref:`npc<classes_npc>` and :ref:`eweapon<classes_eweapon>`.

Try changing it
---------------

* Make the enemy walk toward the Hero when they are close, instead of in a random direction.
* Shoot three fireballs in a spread instead of one.
