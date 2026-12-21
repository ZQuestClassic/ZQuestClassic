// The name of a class can already be another type, such as an enum. That's only a
// warning, and the class still works.
enum Foo
{
	A,
	B
};

class Foo
{
	int x;

	Foo()
	{
		x = 1;
	}
}

ffc script UsesFoo
{
	void run()
	{
		auto f = new Foo();
		f->x = 2;
	}
}
