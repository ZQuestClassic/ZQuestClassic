Coming from other languages
===========================

ZScript looks a lot like C, C++ or Java: braces, semicolons, ``if``, ``while``, ``for``,
``switch``, and functions with typed parameters. This page lists where it differs.

Scripts run frame by frame
--------------------------

The engine starts a script by calling its ``run()``
function once, and the script pauses at each ``Waitframe()`` until the next frame. Any function can
wait like this (not just ``run()``), which makes it easy to write things that take time,
like "walk for 30 frames, then shoot".

Scripts never run at the same time as each other. Each one runs until it waits, then the next one
runs, in a fixed order each frame. A loop that never waits would freeze the whole game. See
:doc:`/zscript/lang/frame_timings` for the order.

Scripts are attached to things
------------------------------

Every script has a type, written before ``script``: ``ffc script``, ``npc script``, and so on.
The type decides what the script runs on, and when it starts and stops.

Each object runs its own copy of the script, so every enemy with an ``npc script`` has its
own copy, with its own local variables. See :doc:`choosing_a_script_type`.

Inside ``run()``, ``this`` is the object the script runs on.

.. _learn_static_members:

Script members are static by default
------------------------------------

A script's variables and functions (other than ``run()``) are ``static`` by default, like
``static`` members of a class in C++ or Java. This means:

* A variable declared inside a script, outside its functions, has one value shared by every copy
  of the script that is running. Two enemies running the same ``npc script`` would overwrite each
  other's value.
* A function other than ``run()`` can't use ``this``.

The examples here keep per-copy values in local variables inside ``run()``, and pass ``this`` to
the other functions as a parameter. To give a script real instance variables instead, mark
those variables ``nonstatic``. Mark any function that uses them, or uses ``this``, ``nonstatic``
too:

.. zscript::

	npc script Example
	{
		nonstatic int hits; // One value for each enemy running the script.

		void run()
		{
			...
		}

		nonstatic void OnHit()
		{
			hits += 1;
			this->HP += 1; // nonstatic functions can use this.
		}
	}

``#option DEFAULT_STATIC_SCRIPT_MEMBERS off`` at the top of a file, or at the top of one
script, makes every script member there non-static, without the keyword. Without it, members
are static for now, but a future version may make them non-static by default. Instance
variables are new in 3.0. In 2.55, every script variable is shared.
See :ref:`Instance Variables<script_static>`.

Numbers
-------

ZScript's number types don't mean what they do in C.

* ``int`` is a fixed-point number with 4 decimal places, not an integer, and ranges from about
  -214748 to 214748. So ``5 / 2`` is ``2.5``. Use ``Floor()`` to round down (``Floor(-2.5)``
  is ``-3``), or ``Truncate()`` :since:`3.0` to drop the decimals (``Truncate(-2.5)`` is ``-2``).
* ``float`` is just another name for ``int``.
* ``long`` is a 32-bit integer, written with an ``L``: ``100000L``. But math on two ``long``
  values, or on a ``long`` and an ``int``, often gives surprising results
  (:ref:`examples<types_long_arithmetic>`). Avoid it until you need numbers bigger than an
  ``int`` holds.
* Going past the limits wraps around, without an error.

See :doc:`/zscript/lang/types/index` and :doc:`/zscript/lang/literals`.

Objects and ``->``
------------------

Members of an object are always used with ``->``, never ``.``, as in ``Hero->X``, ``Screen->NPCs``,
``enemy->HP``. This is true for the engine's objects and for objects of your own classes alike.
``.`` is only for names inside a script, like ``MyScript.SPEED``. Names inside a namespace use
``::``, like ``MyNamespace::SPEED``.

Variables of an object type hold a reference to the object, which the docs call a "pointer".
There is no ``*``, ``&`` or pointer arithmetic, and copying a pointer doesn't copy the object.

Some engine objects, like ``Hero``, ``Screen``, ``Game`` and ``Input``, are always there. Others,
like an ``npc`` or an ``lweapon``, come and go. When the engine removes one, every pointer to it
becomes invalid. Check ``isValid()`` before using a pointer you kept from an earlier frame.

Using an invalid pointer doesn't stop the script. It prints an error to the console and gives
back a default value instead. Most mistakes at runtime work like this, so keep the console open
(in the player: ``ZC > Show Console``).

See the :ref:`Globals<zsdoc_globals>` and :ref:`Classes<zsdoc_classes>` sections of the
reference for everything the engine offers.

Arrays and strings
------------------

Arrays are declared with ``[]`` after the type: ``int[] values = {1, 2, 3};``. Strings are arrays
of characters ending with a 0, like in C: ``char32[] name = "Bob";``. ``printf()`` formats text
like C's (``%d`` for numbers, ``%s`` for strings) and prints it to the console. See
:doc:`/zscript/lang/declarations/arrays_strings`.

``for`` can also loop over an array: ``for (enemy : Screen->NPCs)``. See
:doc:`/zscript/lang/control_flow/index` for this and other loops C doesn't have.

Variables and saving
--------------------

* Variables declared outside any script or function are global. They, and global arrays, are
  saved in the player's save file, so they keep their values between play sessions.
* For variables declared inside a script, see `Script members are static by default`_.
* Constants (``const int SPEED = 2;``) don't take up memory at runtime. Use them for any number
  you might want to tweak.

See :doc:`/zscript/lang/declarations/index`.

Libraries
---------

``#include "std.zh"`` adds the standard library that comes with ZQuest Classic, with
functions like ``Rand(min, max)`` and ``Angle()``. Most scripts include it. Other files
are included the same way. See :ref:`learn_include_paths` for where the
compiler looks for them.

Scrolling regions
-----------------

A region joins several screens into one larger area that scrolls :since:`3.0`. Inside one:

* ``X`` and ``Y`` of the Hero, enemies, weapons, FFCs and combos are positions in the whole
  region, not in the current screen. ``Screen->ComboD[]`` and the other combo arrays cover every
  combo in the region, and ``ComboAt(x, y)`` turns a position into an index for them.
* Scripts draw relative to the region too, so drawing at an enemy's ``X`` and ``Y`` still lines
  up with the enemy. Something drawn at a fixed spot, like the text in :doc:`first_script`,
  stays at that spot in the region and scrolls out of view with it. ``Viewport->X`` and
  ``Viewport->Y`` say where the visible part of the region is.

On a screen that isn't part of a larger region, the region is just that screen, so the same
script works on both.

The :doc:`/tutorials/z3_user_guide` explains how to set up regions in the editor and how they
change a quest. For scripting, see :ref:`Region<globals_region>`,
:ref:`Viewport<globals_viewport>` and :ref:`Screen<globals_screen>`.

.. _learn_255:

2.55
----

These pages are written for 3.0. Most of the examples also work in 2.55. Two need changes:

* :doc:`sword_stab` uses ``PierceCount``, which 2.55 doesn't have. Remove that line, and the
  sword disappears after its first hit.
* :doc:`follow_hero` uses an exported variable, which 2.55 doesn't have. That page shows the
  2.55 way, with ``InitD[]``.

Some steps in the editor are different too:

* There is no ``Script Setup`` or ``Pickup Script Setup`` button. Instead, choose the script from
  a list on the same tab. The ``InitD[]`` fields are on that tab too.
* The item list has no ``<New Item>``. For :doc:`supply_crate`, edit an item your quest doesn't
  use instead.
* For :doc:`enemy_bounty`, ``Run from Start`` is on the ``GenScript`` tab itself, so there is no
  ``Edit`` button to press.

2.55 also has no instance variables (see `Script members are static by default`_), no
debugger, and no scrolling regions. Pages in the reference mark what is new with
"Added in version" notes.

Other features
--------------

ZScript also has classes (with garbage collection, so no ``delete``), enums, namespaces, and
templates. See :doc:`/zscript/lang/types/classes` and the rest of the language reference.
