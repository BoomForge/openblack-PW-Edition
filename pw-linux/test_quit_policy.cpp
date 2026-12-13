#include <cassert>
#include "PWQuitPolicy.h"

int main()
{
	using namespace openblack::pw;
	static_assert(RequestQuitOnEscape(false));
	static_assert(!RequestQuitOnEscape(true));
	static_assert(QuitConfirmed(true, 1));
	static_assert(!QuitConfirmed(true, 0));
	static_assert(!QuitConfirmed(true, -1));
	static_assert(!QuitConfirmed(false, 1));
	assert(!QuitConfirmed(false, -1));
}
