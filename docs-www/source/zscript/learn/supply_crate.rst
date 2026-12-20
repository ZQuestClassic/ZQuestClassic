Supply crate
============

An item that gives some rupees and a key when the Hero picks it up.

.. zscript::
	:file: /../../tests/scripts/tutorial/supply_crate.zs
	:playground:

Try it
------

#. Save the script as ``scripts/supply_crate.zs``, and add ``#include "supply_crate.zs"`` to
   ``entry.zs``. Then compile and press ``Smart Assign``.
#. Make a new item: open ``Quest > Items`` and double-click ``<New Item>``, at the end of the
   list. Name it ``Supply crate``.
#. Set its ``Type`` to ``zz067``. The types whose names start with ``zz`` are reserved for
   scripters. They do nothing by themselves, so the item does only what your script does. Don't
   leave the type as ``Non-gameplay Items``: enemies never drop those.
#. On the ``GFX`` tab inside the ``Graphics`` tab, click the tile and pick a picture for the
   item. An item without one is invisible.
#. On the ``Scripts`` tab, press ``Pickup Script Setup`` and choose ``SupplyCrate``. Then press
   ``OK`` to save the item.
#. Go to a screen, and set the new item as the screen's item with ``Screen > Item``. If it isn't
   where the Hero can reach it, drag it on the screen to move it. Then test the quest and pick
   it up.

What's new
----------

Counters are described in :ref:`Game<globals_game>`.

Action scripts
	Besides its Pickup script, each item has an Action script, which runs when the Hero uses the
	item. In both, ``this`` is the item's data from the Item Editor. See
	:ref:`itemdata<classes_itemdata>`.

Try changing it
---------------

* Give the item a random reward instead, like a key, bombs or a heart.
* Make the reward bigger the more items of this kind the Hero has picked up. A global variable
  (declared outside the script) keeps its value for the whole game.
