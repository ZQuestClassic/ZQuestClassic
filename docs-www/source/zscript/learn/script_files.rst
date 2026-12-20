Working with script files
=========================

In :doc:`first_script` you pasted a script straight into the script buffer. That's fine for one
script, but it gets hard to manage after a few. So before the next part, move your scripts into
files. Then each script will have its own file, which you can edit in any text editor (or in
:ref:`Visual Studio Code<vscode>`, which shows errors as you type).

Keep your scripts in files
--------------------------

#. Find your saved ``.qst`` file (testing in :doc:`first_script` asked you to save it). The
   compiler looks for scripts in a folder named ``scripts`` next to it, so make that folder.
#. In that folder, make a text file named ``hello_world.zs``. Open the script buffer
   (``ZScript > Compile ZScript...``, then ``Edit``), cut the Hello World script out of it, and
   paste it into the file.
#. In the same folder, make a file named ``entry.zs``, with this line in it:

   .. zscript::

      #include "hello_world.zs"

#. Replace everything in the script buffer with this one line, and press ``OK``:

   .. zscript::

      #include "entry.zs"

#. Press ``Compile``, then ``Smart Assign``. The quest works just as before. It's the same
   script, now read from a file.

Your folder now looks like this:

.. code-block:: none

	MyQuest.qst
	scripts/
	    entry.zs
	    hello_world.zs

``#include`` reads another file in, as if it were pasted at that spot. The buffer includes
``entry.zs``, and ``entry.zs`` has an ``#include`` line for every script in your quest. Files in
subfolders work too, like ``#include "bosses/ancient_mage.zs"``.

From now on:

* To add a script, save it as a new file in ``scripts``, add an ``#include`` line for it to
  ``entry.zs``, then compile and press ``Smart Assign``.
* To change a script, edit its file, then compile and press ``Smart Assign``.

You won't need to open the script buffer again.

.. _learn_slots:

Script slots
------------

A quest can only run scripts that are in a slot. Each script type has its own list of slots,
and wherever the editor lets you pick a script (an FFC's ``Script Setup``, an enemy's
``Scripts`` tab, and so on), it lists the scripts in the slots of that type.

When compiling finishes, there are three ways to fill slots:

* ``Smart Assign`` puts each new script in the first empty slot of its type, and updates the
  scripts that already have a slot. Global and Hero scripts are different. They only go in a
  slot with the same name as the script, like ``Active``, and only if that slot is empty.
* ``Quick Assign`` only updates the scripts that already have a slot.
* ``OK`` opens the slots dialog, to choose slots yourself. Pick a script on the right, a slot
  on the left, and press ``<<``.

.. _learn_include_paths:

Include Paths
-------------

The **include paths** are the folders where the compiler looks for the files you ``#include``. By
default, they are the ``include``, ``headers`` and ``scripts`` folders where ZQuest Classic is
installed. These hold the libraries that come with ZQuest Classic, like ``std.zh``. The compiler
also always looks in the ``scripts`` folder next to your quest.

To add more folders, open ``ZScript > Compiler Settings`` and edit ``Include Paths`` on the
``Global Settings`` tab. Separate the folders with semicolons. These settings apply to every quest.
To add a folder for one quest only, see :ref:`#includepath<included_paths>`.

(In 2.55, the ``scripts`` folder next to the quest is only searched from 2.55.13 on. In older
versions, you'll have to add the full path of that folder to the include paths.)

.. _vscode:

Visual Studio Code
------------------

Visual Studio Code is a free code editor. With the ZScript extension, it shows errors as you type.
You can also hover over a name to read its documentation, or jump to where it is defined.

#. Install `VS Code <https://code.visualstudio.com/>`_.
#. In VS Code, open the Extensions view (the squares icon on the left), search for
   ``zquest-lsp``, and press ``Install``. You can also install it from its
   `Marketplace page <https://marketplace.visualstudio.com/items?itemName=cjamcl.zquest-lsp>`_.
#. Tell the extension where ZQuest Classic is installed. In the Extensions view, click the gear
   icon next to ``zquest-lsp``, choose ``Settings``, and set ``Installation Folder`` to the
   folder ZQuest Classic is in.
#. In the same settings, find ``Default Include Paths`` and click ``Edit in settings.json``. Add
   the full path of your ``scripts`` folder to the ``zscript.defaultIncludePaths`` list, and
   keep ``"include"`` in it:

   .. code-block:: none

      "zscript.defaultIncludePaths": [
          "include",
          "/path/to/MyQuest/scripts"
      ]

   The extension doesn't look in that folder by itself, so without this,
   ``#include "hello_world.zs"`` in ``entry.zs`` shows an error.
#. Open your ``scripts`` folder with ``File > Open Folder``.

Files ending in ``.zs``, ``.zh`` or ``.z`` now get colors, errors and tooltips. Hover over a
name to see its documentation, or right-click it and choose ``Go to Definition``.

Next, :doc:`follow_hero` makes the FFC move.
