// The unknown parent class is an error even if the name of the class is already
// another type.
enum child
{
	A,
	B
};

// @extends does_not_exist
class child
{
	int b;
}
