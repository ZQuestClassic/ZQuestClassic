// The garbage collector only knows about objects in variables typed as an object, and in untyped
// arrays. The option ON_UNTRACKED_OBJECT finds the ones stored elsewhere. It is off by default.

class UntrackedFoo
{
	untyped any;
	UntrackedFoo foo;
}

untyped off_by_default = new bitmap(1, 1); // OK.

UntrackedFoo makeFoo()
{
	return new UntrackedFoo();
}

void takesUntyped(untyped value) {}

namespace Warns
{
	#option ON_UNTRACKED_OBJECT warn

	untyped global_bitmap = new bitmap(1, 1); // Warn.

	generic script errors_untracked_object
	{
		void run()
		{
			UntrackedFoo foo = new UntrackedFoo();
			auto auto_foo = makeFoo();
			foo->foo = auto_foo;
			UntrackedFoo no_foo = NULL;
			untyped nothing = NULL;
			untyped number = 1;

			// Warn.
			untyped a = foo;
			a = makeFoo();
			foo->any = foo;
			untyped b = new bitmap(1, 1);
			untyped c = {1, 2};
			untyped d = "text";
			a ?:= foo;

			// Warn: a cast doesn't keep it alive.
			int e = <int>foo;
			long f = <long><untyped>foo;
			UntrackedFoo g = <untyped>foo; // OK.

			// OK: untyped arrays keep track of the objects in them.
			untyped arr[] = {foo, 1};
			arr[0] = foo;
			Screen->D[0] = foo;

			// Warn: but not if they can't tell it is an object, and other arrays never do.
			arr[1] = <untyped>foo;
			int nums[1];
			nums[0] = <int>foo;

			// OK: these aren't checked.
			takesUntyped(foo);
			bool h = <bool><untyped>foo;
			if (foo) {}

			{
				#option ON_UNTRACKED_OBJECT off

				untyped i = foo; // OK.
			}
			{
				#option ON_UNTRACKED_OBJECT error

				untyped i = foo; // Error.
			}

			// Only the warning from LEGACY_ARRAYS.
			int j = {1, 2};
		}
	}
}
