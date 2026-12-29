// Recreating the engine in one process must not reuse another arena's cached
// VM string. Regression for process-static state in get_voice_char.
#include <cstdio>
#include <filesystem>
#include <string>
#include <unistd.h>

#include "core/engine.h"
#include "platform/apple/apple_platform.h"

int main(int argc, char **argv) {
	if (argc != 2) return 2;
	char saves[] = "/tmp/ore-engine-restart-XXXXXX";
	if (!mkdtemp(saves)) return 2;
	bool ok = true;
	auto check = [&](bool value, const char *message) {
		if (!value) {
			fprintf(stderr, "FAIL: %s\n", message);
			ok = false;
		}
	};
	std::string firstName, secondName;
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
		auto fn = engine.vm.native(0xb);
		auto args = engine.vm.mem().alloc(8, "voice query");
		engine.vm.mem().wr32(args, 0);
		engine.vm.mem().wr32(args + 4, 3);
		uint32_t p = uint32_t(fn(engine.vm, args));
		check(p != 0, "first engine returns a voice name pointer");
		firstName = engine.vm.mem().cstr(p);
		check(!firstName.empty(), "first engine voice name is readable");
	}
	{
		ore::ApplePlatform platform(saves);
		ore::EngineConfig config;
		config.data_dir = argv[1];
		ore::Engine engine(platform, config);
		std::string error;
		if (!engine.boot(&error)) {
			fprintf(stderr, "reboot: %s\n", error.c_str());
			return 1;
		}
		auto fn = engine.vm.native(0xb);
		auto args = engine.vm.mem().alloc(8, "voice query");
		engine.vm.mem().wr32(args, 0);
		engine.vm.mem().wr32(args + 4, 3);
		uint32_t first = uint32_t(fn(engine.vm, args));
		check(std::string(engine.vm.mem().cstr(first)) == firstName, "second engine returns the same first name");
		engine.vm.mem().wr32(args, 1);
		uint32_t second = uint32_t(fn(engine.vm, args));
		secondName = engine.vm.mem().cstr(second);
		check(!secondName.empty(), "second character name is readable");
		check(first != second, "distinct voice characters keep distinct pointers");
		check(std::string(engine.vm.mem().cstr(first)) == firstName, "first voice string survives another query");
		engine.vm.mem().wr32(args, 0);
		uint32_t repeat = uint32_t(fn(engine.vm, args));
		check(repeat == first, "repeated query reuses the engine-owned string");
		check(std::string(engine.vm.mem().cstr(repeat)) == firstName, "repeated query keeps its contents");
	}
	std::filesystem::remove_all(saves);
	if (ok) puts("engine_restart: voice strings stay per-engine and stable across queries");
	return ok ? 0 : 1;
}
