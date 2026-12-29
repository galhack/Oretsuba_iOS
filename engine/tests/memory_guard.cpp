// Invalid VM pointers must raise a VM fault instead of overflowing the
// 16-byte scratch buffer used for out-of-arena accesses.
#include <cstdio>
#include <filesystem>
#include <string>
#include <unistd.h>

#include "core/engine.h"
#include "platform/apple/apple_platform.h"

int main(int argc, char **argv) {
	if (argc != 2) return 2;
	char saves[] = "/tmp/ore-memory-guard-XXXXXX";
	if (!mkdtemp(saves)) return 2;
	bool ok = true;
	auto check = [&](bool value, const char *message) {
		if (!value) {
			fprintf(stderr, "FAIL: %s\n", message);
			ok = false;
		}
	};
	{
		ore::ApplePlatform platform(saves);
		ore::EngineConfig config;
		config.data_dir = argv[1];
		ore::Engine engine(platform, config);
		std::string error;
		if (!engine.boot(&error)) {
			fprintf(stderr, "boot: %s\n", error.c_str());
			return 1;
		}
		auto &mem = engine.vm.mem();
		auto args = mem.alloc(16, "guard test");
		const std::string long_text(256, 'x');
		uint32_t source = mem.alloc_string(long_text);
		mem.wr32(args, 0x0f000000u);  // below the arena base
		mem.wr32(args + 4, source);
		auto strcpy_fn = engine.vm.native(0x39);
		check(strcpy_fn && strcpy_fn(engine.vm, args) != 0, "strcpy returned without crashing");
		check(mem.faulted() && mem.fault_addr() == 0x0f000000u, "long strcpy into an invalid address raises a VM fault");
		mem.clear_fault();
		uint32_t dest = mem.alloc(32, "destination");
		std::string original = "preserved destination bytes";
		memcpy(mem.host(dest, original.size() + 1), original.c_str(), original.size() + 1);
		mem.wr32(args, dest);
		mem.wr32(args + 4, 0x0f000000u);
		mem.wr32(args + 8, 256);
		auto memcpy_fn = engine.vm.native(0x4e);
		check(memcpy_fn && memcpy_fn(engine.vm, args) == 0, "invalid memcpy is rejected");
		check(mem.faulted(), "invalid source/destination length raises a VM fault");
		check(std::string(mem.cstr(dest)) == original, "rejected memcpy leaves the valid destination intact");
	}
	std::filesystem::remove_all(saves);
	if (ok) puts("memory_guard: invalid long string and memory copies fault safely");
	return ok ? 0 : 1;
}
