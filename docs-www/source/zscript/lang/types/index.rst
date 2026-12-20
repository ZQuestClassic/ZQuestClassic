.. _zslang_types:

.. _types:

Types
=====

.. _types_prim:

Primitive Types
---------------

.. table::
	:widths: auto

	+---------------+-----------------------------------------------------------------------+
	| name          | description                                                           |
	+===============+=======================================================================+
	| | `int`       | Numeric types. Despite their names, these are neither integers nor    |
	| | `float`     | floating-point numbers, but instead fixed-point numbers ranging       |
	|               | `-214748.3648` to `214748.3647`.                                      |
	+---------------+-----------------------------------------------------------------------+
	| `long`        | Long integer type. Values range from `-2147483648L` to                |
	|               | `2147483647L`. :ref:`Special bitwise behavior<operator_blurb>`.       |
	+---------------+-----------------------------------------------------------------------+
	| `auto`        | Type will be automatically determined by the parser. Cannot be used   |
	|               | in a 'group declaration', ex. `<error>auto x = 5, y = 2;</error>`     |
	+---------------+-----------------------------------------------------------------------+
	| `void`        | Lack of a type; used to indicate a function returns nothing.          |
	+---------------+-----------------------------------------------------------------------+
	| `untyped`     | General type; almost all types implicity cast to `untyped`.           |
	+---------------+-----------------------------------------------------------------------+
	| `bool`        | Boolean type; available values `true`, `false`.                       |
	+---------------+-----------------------------------------------------------------------+
	| `char32`      | Character type. Same boundaries as `int`, mainly exists for           |
	|               | typecasting. Used by char/string literals.                            |
	+---------------+-----------------------------------------------------------------------+
	| `rgb`         | Color type, used to represent color values. See:                      |
	|               | :ref:`CreateRGB<globals_graphics_fun_creatergb>`. Holds a value from  |
	|               | `0L` to `0xFFFFFFL` (or `0x3F3F3FL` if the compatibility |qr|         |
	|               | ``Scripts use 6-bit color (0-63) instead of 8-bit (0-255)`` is on).   |
	|               | Does not implicitly cast to other primitive types.                    |
	+---------------+-----------------------------------------------------------------------+

.. note::
	`int` and `float` are the *same type* to the compiler; the two names exist only for readability.
	This means two functions that differ only by `int` vs `float` in their parameters have the same
	signature, and declaring both is an error (``Error S004: Function ... was already declared with that type signature``).

.. _types_long_arithmetic:

.. note::
	Most operators still treat a `long` as a fixed-point number, like an `int`. So `6L / 2L` is
	`30000L`, and `2L * 3L` is `0L`. Mixing a `long` with an `int` uses the `int`'s raw
	fixed-point value, so `5L + 1` is `10005L`, and `5L == 5` is false. A `long` times or divided
	by an `int` (`5L * 3`) gives the expected result.

.. note::
	:ref:`Character literals<zslang_literals>` (ex. `'a'`) have the type `char32`, and
	:ref:`string literals<string_literals>` have the type `char32[]`. When several overloads of a
	function could accept one of these literals, the overload taking `char32` / `char32[]` is chosen
	over one taking `int` / `int[]`.

	.. zscript::

		void foo(char32 c) { Trace(1); }
		void foo(int n) { Trace(2); }

	.. zscript::
		:style: body

		foo('c'); // prints '1.0000'
		foo(16);  // prints '2.0000'

.. _types_const:

'Constant' types
----------------

By adding the `const` modifier to a type, that type becomes "constant". Declaring
a Variable with a constant type instead declares a Constant.

:ref:`Full section on constants<constants>`.

Other Types
-----------

For documentation on existing other types, see the :ref:`internal class / constant documentation<zsdoc_index>`.

Custom Types
------------

.. toctree::
	:maxdepth: 1

	/zscript/lang/types/typedef
	/zscript/lang/types/classes
	/zscript/lang/types/enums
