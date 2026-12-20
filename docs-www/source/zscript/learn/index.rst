.. _zscript_learn:

Learn ZScript
=============

These pages teach ZScript by example. Each example is a short script that does one thing,
with comments that explain it, and steps to try it in a quest.

They are written for people who have written code before, but not ZScript. If you have never
programmed, start with the "Learn the Basics" chapters of
`learn-c.org <https://www.learn-c.org/>`__, because these pages don't explain variables, loops or
functions. It's a free tutorial for C, which ZScript looks a lot like, and you can run its
examples in your browser.

The pages are written for ZQuest Classic 3.0. Most examples also work in 2.55 with small
changes, listed in :ref:`2.55<learn_255>`.

Start here
----------

:doc:`first_script` adds a "Hello, world!" script to a quest. :doc:`script_files` then moves it
into a file, which is how every example after it is added.

.. toctree::
	:maxdepth: 1

	first_script
	script_files

Overviews
---------

Two short pages to read before the examples, and to come back to as you go. One covers how
ZScript differs from C, C++ and Java. The other helps you choose a script type.

.. toctree::
	:maxdepth: 1

	coming_from_other_languages
	choosing_a_script_type

Examples
--------

.. toctree::
	:maxdepth: 1

	examples

When you want to know more about something you saw here, look it up in the rest of the
:ref:`ZScript documentation<zsdoc_index>`. It describes the whole language, and every
variable and function scripts can use.

For bigger scripts to read, see:

* The `test scripts <https://github.com/ZQuestClassic/ZQuestClassic/tree/main/tests/scripts>`__
  in the ZQuest Classic repository.
* The `script database <https://www.purezc.net/index.php?page=scripts>`__ on PureZC, with
  scripts that quest makers share.

.. These example scripts are in the ZQuest Classic repository, in tests/scripts/tutorial.
.. They are compiled every time ZQuest Classic is tested, so they keep compiling in new versions.
