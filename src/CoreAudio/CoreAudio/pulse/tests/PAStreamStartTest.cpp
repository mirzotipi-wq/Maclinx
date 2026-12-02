// Original completion/lifetime tests; no PulseAudio server is simulated here.
#include "../PAStreamStart.h"
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <thread>

#define CHECK(condition) do { if (!(condition)) { \
	std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #condition); \
	std::exit(1); } } while (false)

int main()
{
	using namespace std::chrono;
	using Result = PAStreamStart::Result;
	PAStreamStart pending;
	CHECK(pending.wait(milliseconds(0)) == Result::Pending);
	pending.complete(true);
	CHECK(pending.wait(milliseconds(0)) == Result::Ready);
	// Later teardown cannot rewrite the recorded successful establishment.
	pending.complete(false);
	CHECK(pending.wait(milliseconds(0)) == Result::Ready);

	PAStreamStart canceled;
	canceled.complete(false);
	canceled.complete(true);
	CHECK(canceled.wait(milliseconds(0)) == Result::Failed);

	// Both blocked callers are released, and the token outlives its stream owner.
	auto owner = std::make_shared<PAStreamStart>();
	auto token = owner;
	std::atomic<unsigned> passed{0};
	std::thread first([token, &passed] {
		if (token->wait(seconds(2)) == Result::Failed)
			passed.fetch_add(1);
	});
	std::thread second([token, &passed] {
		if (token->wait(seconds(2)) == Result::Failed)
			passed.fetch_add(1);
	});
	owner->complete(false);
	owner.reset();
	first.join();
	second.join();
	CHECK(passed.load() == 2);

	// A canceled attempt cannot poison a replacement's independent completion.
	auto retry = std::make_shared<PAStreamStart>();
	token->complete(true);
	retry->complete(true);
	CHECK(token->wait(milliseconds(0)) == Result::Failed);
	CHECK(retry->wait(milliseconds(0)) == Result::Ready);
	std::puts("PASS PAStreamStart completion/cancellation/lifetime contracts; no server execution");
	return 0;
}
