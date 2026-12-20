Follow the Hero
===============

An FFC that slowly drifts toward the Hero, like a ghost. Its speed is a setting that quest
makers can change in the editor.

.. zscript::
	:file: /../../tests/scripts/tutorial/follow_hero.zs
	:playground:

Try it
------

Save the script as ``scripts/follow_hero.zs``, add ``#include "follow_hero.zs"`` to
``entry.zs``, then compile and press ``Smart Assign`` (see :doc:`script_files`). Then place an
FFC with ``FollowHero`` as its script, as in :doc:`first_script`. Pick a combo that is easy to
see, so you can watch the FFC move. Then test the quest and walk around.

To make it faster, set ``Speed`` to ``1`` or ``2`` in the FFC's ``Script Setup``, on the
``Exports`` tab.

What's new
----------

Positions
	``X`` and ``Y`` give the top-left corner of an object. A screen is 256 by 176 pixels, and a
	combo is 16 by 16.

Numbers
	A speed of ``0.5`` works because ``int`` has 4 decimal places in ZScript, unlike in C. See
	:doc:`coming_from_other_languages`.

Exported variables
	An :ref:`exported variable<script_exports>` is a setting that quest makers set in the
	editor, with a name and help text. It needs ``nonstatic``, because script variables are
	static by default (see :ref:`learn_static_members`).

In 2.55
-------

2.55 has no exported variables. Scripts there get their settings from the parameters of
``run()`` instead, which the editor fills in from the ``InitD[]`` tab of ``Script Setup``, in
order. This still works in 3.0, and you will see it in older scripts.

.. zscript::

	ffc script FollowHero
	{
		// speed comes from InitD[0].
		void run(int speed)
		{
			// A field left blank gives 0, so pick a default.
			if (speed <= 0)
				speed = 0.5;

			// ... the same loop as above ...
		}
	}

Try changing it
---------------

* Make the FFC run away from the Hero instead.
* Stop the FFC a few pixels away from the Hero instead of right on top of them.
  :ref:`Distance()<globals_fun_distance>` gives the distance between two points.
