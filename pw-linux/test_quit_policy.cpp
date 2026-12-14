#include <cassert>
#include "PWQuitPolicy.h"

int main()
{
	using namespace pw;
	static_assert(InitialRunState(true));
	static_assert(!InitialRunState(false));
	bool running = InitialRunState(true);
	assert(running); // A desktop run needs no first SDL event to start.
	running = ContinueRunning(running, true);
	assert(running);
	running = ContinueRunning(running, false); // Accepted quit.
	running = ContinueRunning(running, true); // A later event cannot resurrect it.
	assert(!running);
	static_assert(RequestQuitOnEscape(false));
	static_assert(!RequestQuitOnEscape(true));
	static_assert(QuitConfirmed(true, 1));
	static_assert(!QuitConfirmed(true, 0));
	static_assert(!QuitConfirmed(true, -1));
	static_assert(!QuitConfirmed(false, 1));
	assert(!QuitConfirmed(false, -1));
}
