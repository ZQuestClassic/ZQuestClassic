// How an enum value mixes with other values given for a template type.

enum Fruit { APPLE, PEAR, PLUM, FIG };
enum Tool { SAW, FILE, RASP };

T Pick<T>(T a, T b) { return a; }
void Fill<T>(T value, T[] arr) {}

// OK: the first plain number decides the type, wherever the enum values are.
CONST_ASSERT(Min(FIG, 2) == 2 && Min(2, FIG) == 2);
CONST_ASSERT(Max(PEAR, 2, FIG) == 3 && Max(PEAR, RASP, 5) == 5 && Max(5, PEAR, RASP) == 5);

generic script errors_enum_templates
{
	void run()
	{
		Fruit fruits[] = {APPLE, PEAR};
		int numbers[] = {1, 2};
		untyped u;

		// OK.
		Fruit a = Pick(FIG, PLUM);
		Fruit b = Pick(FIG, u);
		ArrayPushBack(fruits, PLUM);
		Fill(PLUM, fruits);

		// Error: different enums, with no number to settle on.
		int c = Max(PEAR, RASP);
		// Error: the result is a number, not the enum.
		Fruit d = Pick(FIG, 2);
		// Error: an array of enum values does not take numbers.
		ArrayPushBack(fruits, 99);
		ArrayCopy(fruits, numbers);
		Fill(PLUM, numbers);
	}
}
