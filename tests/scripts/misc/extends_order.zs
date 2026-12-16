// A class can extend a class that is defined after it.

// @extends parent
class child
{
	int b;

	child()
	{
		a = 1;
		b = 2;
	}
}

class parent
{
	int a;

	int sum()
	{
		return a + 10;
	}
}

generic script extends_order
{
	void run()
	{
		child c = new child();
		printf("%d %d\n", c->sum(), c->b);
	}
}
