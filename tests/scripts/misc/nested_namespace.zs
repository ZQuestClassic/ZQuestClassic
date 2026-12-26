// A namespace can be declared with any number of nested names at once.

namespace nested_namespace_empty::a::b::c {}

using namespace nested_namespace_empty::a::b::c;

namespace nested_namespace::a::b::c
{
	int get()
	{
		return 1;
	}
}

namespace nested_namespace::a
{
	int get()
	{
		return 2;
	}
}

namespace nested_namespace
{
	int sum()
	{
		return nested_namespace::a::b::c::get() + nested_namespace::a::get();
	}
}
