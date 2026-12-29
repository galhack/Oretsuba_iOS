// S04_13B names SE\SE23.OGG while the shipped archive contains se023.ogg.
// Check the narrow numeric-SE alias without weakening missing-file handling.
#include <cstdio>
#include <filesystem>
#include <unistd.h>

#include "core/engine.h"
#include "platform/apple/apple_platform.h"

int main(int argc, char **argv) {
	if (argc != 2) return 2;
	char saves[] = "/tmp/ore-sound-fallback-XXXXXX";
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
		int alias = engine.sound.obj_new_static("SE\\SE23.OGG", 0);
		check(alias > 0, "short numeric SE name resolves to the zero-padded archive entry");
		check(engine.sound.obj_length_ms(alias) > 0, "resolved sound decodes with a positive length");
		int canonical = engine.sound.obj_new_static("SE\\SE023.OGG", 0);
		check(canonical > 0, "canonical zero-padded name still loads");
		check(engine.sound.obj_new_static("SE\\SE999.OGG", 0) == 0, "unknown numeric SE still fails");
		check(engine.sound.obj_new_static("SE\\SE23.WAV", 0) == 0, "alias does not extend to other extensions");
		engine.sound.obj_free_all();
	}
	std::filesystem::remove_all(saves);
	if (ok) puts("sound_fallback: S04_13B alias resolves, unknown sounds remain missing");
	return ok ? 0 : 1;
}
