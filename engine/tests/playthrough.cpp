// Drive the real engine through a full story route using only player input.
// The runner advances text by clicking, detects visible choice windows and
// selects their items by clicking their on-screen bounds. No script variables
// are changed and no story native is bypassed.
//
//   playthrough DATA PATCH --chs [--choices 0,2,1,...] [--policy first|last|cycle|random]
//               [--save DIR] [--report FILE] [--shots DIR] [--seed N]
//               [--click-interval N] [--max-frames N] [--stall-frames N]
//               [--shot-frames F,F,...] [--expect-return SCRIPT]
//               [--pause-click A-B] [--original] [--verbose]
#include <sys/resource.h>
#include <unistd.h>
#include <mach/mach.h>

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <vector>

#include "core/engine.h"
#include "platform/apple/apple_platform.h"
#include "stb_image_write.h"
#include "text/message.h"
#include "text/text_system.h"
#include "text/windows.h"

namespace {

struct Clock : ore::ApplePlatform {
	using ApplePlatform::ApplePlatform;
	int64_t clock = 0;
	int64_t now_ms() override { return clock; }
};

struct ChoiceRecord {
	int frame = 0;
	std::string script, where;
	std::vector<std::string> options;
	std::vector<bool> enabled;
	int selected = -1;
	int x = 0, y = 0;
};

struct Transition {
	int frame = 0;
	std::string from, to;
};

std::string json_escape(const std::string &s) {
	std::string out;
	for (unsigned char c : s) {
		switch (c) {
		case '"': out += "\\\""; break;
		case '\\': out += "\\\\"; break;
		case '\b': out += "\\b"; break;
		case '\f': out += "\\f"; break;
		case '\n': out += "\\n"; break;
		case '\r': out += "\\r"; break;
		case '\t': out += "\\t"; break;
		default:
			if (c < 0x20) {
				char buf[8];
				snprintf(buf, sizeof buf, "\\u%04x", c);
				out += buf;
			} else {
				out += char(c);
			}
		}
	}
	return out;
}

bool write_png(const ore::Image &img, const std::string &path) {
	std::vector<uint8_t> rgba(size_t(img.width()) * img.height() * 4);
	for (int y = 0; y < img.height(); ++y)
		for (int x = 0; x < img.width(); ++x) {
			uint32_t p = img.row32(y)[x];
			uint8_t *d = &rgba[(size_t(y) * img.width() + x) * 4];
			d[0] = uint8_t(p >> 16), d[1] = uint8_t(p >> 8), d[2] = uint8_t(p), d[3] = 255;
		}
	return stbi_write_png(path.c_str(), img.width(), img.height(), 4, rgba.data(), img.width() * 4) != 0;
}

ore::SelectWindow *visible_choice(ore::Engine &engine) {
	if (!engine.ui || !engine.text) return nullptr;
	ore::SelectWindow *active = ore::Object::as<ore::SelectWindow>(engine.text->active_select);
	if (active && active->visible() && active->enabled() && active->item_count() > 0) return active;
	for (const auto &owner : engine.ui->controls()) {
		auto *s = dynamic_cast<ore::SelectWindow *>(owner.get());
		if (s && s->visible() && s->enabled() && s->item_count() > 0) return s;
	}
	return nullptr;
}

std::string stack_signature(const ore::Vm &vm) {
	std::string out;
	for (const auto &s : vm.script_stack()) {
		out += s.name;
		out += '/';
	}
	return out;
}

}  // namespace

int main(int argc, char **argv) {
	if (argc < 2) {
		fprintf(stderr, "usage: playthrough DATA [PATCH] [--chs] [--choices ...] [--report FILE]\n");
		return 2;
	}
	std::string data = argv[1], patch;
	int argi = 2;
	if (argi < argc && argv[argi][0] != '-') patch = argv[argi++];
	std::string policy = "first", sequence_text, save_arg, report_path, shots_dir, expect_return;
	std::vector<int> sequence;
	std::set<int> shot_frames;
	std::vector<std::pair<int, int>> pause_clicks;
	int max_frames = 2000000, stall_frames = 30000, click_interval = 6, seed = 1;
	int progress_every = 50000;
	bool chs = false, verbose = false, original = false;
	for (; argi < argc; ++argi) {
		std::string a = argv[argi];
		auto next = [&]() { return argi + 1 < argc ? std::string(argv[++argi]) : std::string(); };
		if (a == "--chs") chs = true;
		else if (a == "--original") original = true;
		else if (a == "--policy") policy = next();
		else if (a == "--choices") sequence_text = next();
		else if (a == "--save") save_arg = next();
		else if (a == "--report") report_path = next();
		else if (a == "--shots") shots_dir = next();
		else if (a == "--shot-frames") {
			std::stringstream ss(next());
			std::string token;
			while (std::getline(ss, token, ',')) {
				if (!token.empty()) shot_frames.insert(atoi(token.c_str()));
			}
		}
		else if (a == "--pause-click") {
			std::string range = next();
			size_t dash = range.find('-');
			if (dash == std::string::npos) {
				fprintf(stderr, "bad --pause-click range %s\n", range.c_str());
				return 2;
			}
			pause_clicks.push_back({atoi(range.substr(0, dash).c_str()), atoi(range.substr(dash + 1).c_str())});
		}
		else if (a == "--seed") seed = atoi(next().c_str());
		else if (a == "--click-interval") click_interval = std::max(2, atoi(next().c_str()));
		else if (a == "--max-frames") max_frames = atoi(next().c_str());
		else if (a == "--stall-frames") stall_frames = atoi(next().c_str());
		else if (a == "--progress") progress_every = atoi(next().c_str());
		else if (a == "--expect-return") expect_return = ore::to_upper_ascii(next());
		else if (a == "--verbose") verbose = true;
		else {
			fprintf(stderr, "unknown option %s\n", a.c_str());
			return 2;
		}
	}
	if (original) chs = false;
	if (chs && patch.empty()) {
		fprintf(stderr, "--chs needs PATCH\n");
		return 2;
	}
	if (policy != "first" && policy != "last" && policy != "cycle" && policy != "random") {
		fprintf(stderr, "unknown policy %s\n", policy.c_str());
		return 2;
	}
	{
		std::stringstream ss(sequence_text);
		std::string token;
		while (std::getline(ss, token, ',')) {
			if (token.empty()) continue;
			char *end = nullptr;
			long v = strtol(token.c_str(), &end, 10);
			if (!end || *end || v < 0 || v > 64) {
				fprintf(stderr, "bad choice index %s\n", token.c_str());
				return 2;
			}
			sequence.push_back(int(v));
		}
	}
	std::string temporary_save;
	if (save_arg.empty()) {
		char tmpl[] = "/tmp/ore-playthrough-XXXXXX";
		if (!mkdtemp(tmpl)) {
			perror("mkdtemp");
			return 2;
		}
		temporary_save = tmpl;
		save_arg = temporary_save;
	} else {
		std::error_code ec;
		std::filesystem::create_directories(save_arg, ec);
		if (ec) {
			fprintf(stderr, "cannot create save dir: %s\n", ec.message().c_str());
			return 2;
		}
	}
	if (!shots_dir.empty()) {
		std::error_code ec;
		std::filesystem::create_directories(shots_dir, ec);
		if (ec) {
			fprintf(stderr, "cannot create shots dir: %s\n", ec.message().c_str());
			return 2;
		}
	}

	bool ok = false;
	std::string reason = "not_started";
	std::string detail;
	int frame = 0;
	int clicks = 0;
	int message_changes = 0;
	std::string last_message;
	std::vector<std::string> recent_messages;
	std::vector<ChoiceRecord> choices;
	std::vector<Transition> transitions;
	std::map<int, uint32_t> final_globals;
	std::vector<std::pair<int, uint64_t>> rss_samples;
	auto current_rss = []() -> uint64_t {
		mach_task_basic_info_data_t info {};
		mach_msg_type_number_t count = MACH_TASK_BASIC_INFO_COUNT;
		if (task_info(mach_task_self(), MACH_TASK_BASIC_INFO, reinterpret_cast<task_info_t>(&info), &count) !=
		    KERN_SUCCESS)
			return 0;
		return info.resident_size;
	};
	rss_samples.push_back({0, current_rss()});
	std::set<std::string> visited, unique_messages;
	std::string last_signature, final_where;
	bool seen_story = false;
	bool reported_failure = false;
	{
		Clock platform(save_arg);
		platform.set_chinese_fonts(chs);
		ore::EngineConfig config;
		config.data_dir = data;
		config.patch_dir = chs ? patch : "";
		config.chinese = chs;
		ore::Engine engine(platform, config);
		std::string error;
		if (!engine.boot(&error)) {
			reason = "boot_failed";
			detail = error;
			reported_failure = true;
		} else {
			std::vector<float> audio(2 * 735);
			int release_at = -1;
			int next_advance = 0;
			int next_title_click = 0;
			int next_skip_decline = 0;
			int title_since = -1;
			int last_activity = 0;
			uint32_t current_choice_handle = 0;
			int choice_ready = 0;
			int choice_clicks = 0;
			int choice_index = 0;
			int cycle_counter = 0;
			uint32_t rng = uint32_t(seed) | 1u;
			auto rng_next = [&]() {
				rng ^= rng << 13;
				rng ^= rng >> 17;
				rng ^= rng << 5;
				return rng;
			};
			auto click = [&](int x, int y) {
				engine.mouse_move(x, y);
				engine.mouse_button(0, true);
				release_at = frame + 1;
				++clicks;
			};
			uint32_t last_msg_hash = 0;
			int last_used = -1;
			uint64_t last_frame_serial = engine.frame_serial();
			auto clicks_paused = [&](int at) {
				for (const auto &r : pause_clicks)
					if (at >= r.first && at <= r.second) return true;
				return false;
			};
			for (frame = 0; frame < max_frames; ++frame) {
				platform.clock = int64_t(frame) * 1000 / 60;
				if (release_at >= 0 && frame >= release_at) {
					engine.mouse_button(0, false);
					release_at = -1;
				}
				const std::string signature = stack_signature(engine.vm);
				const ore::ScriptBlob *script = engine.vm.current_script();
				const std::string script_name = script ? script->name : "-";
				const bool title = script_name == "TITLE" || script_name == "TITLE2";
				const bool scene_skip_prompt = script_name == "SCSKIP";
				ore::SelectWindow *choice = visible_choice(engine);
				if (scene_skip_prompt) {
					// New Game on a profile with cleared endings asks whether to
					// skip each already-read scene. Decline so every route is
					// played in full; Yes is the left button, No the right.
					current_choice_handle = 0;
					if (release_at < 0 && frame >= next_skip_decline && !clicks_paused(frame)) {
						click(480, 260);
						next_skip_decline = frame + 24;
						last_activity = frame;
					}
				} else if (choice) {
					if (choice->handle() != current_choice_handle) {
						current_choice_handle = choice->handle();
						choice_ready = frame + 2;
						choice_clicks = 0;
						ChoiceRecord rec;
						rec.frame = frame;
						rec.script = script_name;
						rec.where = engine.vm.where(engine.vm.pc());
						std::vector<int> enabled;
						for (int i = 0; i < choice->item_count(); ++i) {
							rec.options.push_back(platform.to_utf8(choice->item_text(i), engine.encoding));
							rec.enabled.push_back(choice->item_enabled(i));
							if (choice->item_enabled(i)) enabled.push_back(i);
						}
						if (enabled.empty()) {
							reason = "choice_without_enabled_items";
							detail = engine.vm.where(engine.vm.pc());
							break;
						}
						int wanted = -1;
						if (choice_index < int(sequence.size())) wanted = sequence[size_t(choice_index)];
						if (wanted >= 0 && wanted < choice->item_count() && !choice->item_enabled(wanted)) wanted = -1;
						if (wanted < 0) {
							if (policy == "first") wanted = enabled.front();
							else if (policy == "last") wanted = enabled.back();
							else if (policy == "cycle") wanted = enabled[size_t(cycle_counter++) % enabled.size()];
							else wanted = enabled[rng_next() % enabled.size()];
						}
						rec.selected = wanted;
						choice->item_pos(wanted, rec.x, rec.y);
						choices.push_back(rec);
						++choice_index;
						last_activity = frame;
						if (!shots_dir.empty()) {
							char name[64];
							snprintf(name, sizeof name, "/choice-%03d-f%06d.png", int(choices.size()), frame);
							write_png(engine.framebuffer(), shots_dir + name);
						}
						if (verbose) {
							ore::MessageManager &mm = engine.text->msg();
							fprintf(stderr, "frame %d: choice at %s (type=%u base=%u bits=%u chosen=", frame,
							        rec.where.c_str(), unsigned(mm.choice_type), unsigned(mm.choice_base),
							        unsigned(mm.choice_bits));
							for (int i = 0; i < choice->item_count(); ++i) fprintf(stderr, "%d", mm.choice_chosen(i) ? 1 : 0);
							fprintf(stderr, " g854=");
							uint32_t flags = engine.vm.global_addr(854);
							for (int i = 0; i < choice->item_count() && flags; ++i)
								fprintf(stderr, "%u", engine.vm.mem().rd32(flags + uint32_t(i * 4)));
							fprintf(stderr, "):");
							for (int i = 0; i < int(rec.options.size()); ++i)
								fprintf(stderr, " [%d%s] %s", i, rec.enabled[size_t(i)] ? "" : " disabled",
								        rec.options[size_t(i)].c_str());
							fprintf(stderr, " -> %d at (%d,%d)\n", wanted, rec.x, rec.y);
						}
					}
					if (release_at < 0 && frame >= choice_ready && choice_clicks < 3 && !clicks_paused(frame)) {
						// A menu that remains visible long after its click may not have
						// received the press; retry rather than getting stuck silently.
						if (choice_clicks == 0 || frame >= choice_ready + 180 * choice_clicks) {
							ChoiceRecord &rec = choices.back();
							click(rec.x, rec.y);
							++choice_clicks;
							last_activity = frame;
						}
					}
				} else {
					current_choice_handle = 0;
					if (seen_story && title) {
						if (title_since < 0) title_since = frame;
						if (frame - title_since >= 30) {
							ok = true;
							reason = "returned_to_title";
							break;
						}
					} else {
						title_since = -1;
					}
					if (title && !seen_story && release_at < 0 && frame >= next_title_click && !clicks_paused(frame)) {
						// Unlocking the gallery adds its row and shifts START up.
						const auto &globals = engine.vm.globals();
						bool cleared = globals.size() > 3 && (engine.vm.mem().rd32(engine.vm.global_addr(1)) ||
						                                       engine.vm.mem().rd32(engine.vm.global_addr(2)) ||
						                                       engine.vm.mem().rd32(engine.vm.global_addr(3)));
						click(730, cleared ? 345 : 384);
						next_title_click = frame + 24;
					} else if (seen_story && !title && release_at < 0 && frame >= next_advance && !clicks_paused(frame)) {
						// Advance dialogue by clicking the middle of the text area.
						click(400, 500);
						next_advance = frame + click_interval;
					}
				}
				int status = engine.frame(platform.clock);
				engine.mixer.mix(audio.data(), 735);
				if (!shots_dir.empty() && shot_frames.count(frame)) {
					char name[64];
					snprintf(name, sizeof name, "/frame-%06d.png", frame);
					write_png(engine.framebuffer(), shots_dir + name);
				}
				if (engine.movie && engine.movie_state == 2 && engine.frame_serial() != last_frame_serial)
					last_activity = frame;
				last_frame_serial = engine.frame_serial();
				if (status < 0) {
					reason = "engine_error";
					detail = engine.error();
					reported_failure = true;
					break;
				}
				if (status > 0) {
					const ore::ScriptBlob *ending = engine.vm.current_script();
					if (!expect_return.empty() && ending && ending->name == expect_return && seen_story) {
						// Deliberately short bad endings execute a bare `ret`
						// instead of GameReset/Title. The top-level script
						// finishing is the expected player-visible endpoint.
						ok = true;
						reason = "script_returned";
						detail = ending->name;
						break;
					}
					reason = "engine_quit";
					detail = ending ? ending->name : "quit_requested";
					reported_failure = true;
					break;
				}
				const std::string after_signature = stack_signature(engine.vm);
				if (after_signature != last_signature) {
					Transition t;
					t.frame = frame;
					size_t slash = signature.find('/');
					t.from = slash == std::string::npos ? signature : signature.substr(0, slash);
					const ore::ScriptBlob *now_script = engine.vm.current_script();
					t.to = now_script ? now_script->name : "-";
					if (transitions.empty() || transitions.back().to != t.to || transitions.back().from != t.from)
						transitions.push_back(t);
					last_signature = after_signature;
					last_activity = frame;
					if (after_signature.find("S0") != std::string::npos || after_signature.find("S1") != std::string::npos ||
					    after_signature.find("S2") != std::string::npos || after_signature.find("S3") != std::string::npos ||
					    after_signature.find("S4") != std::string::npos) {
						if (!seen_story && verbose)
							fprintf(stderr, "frame %d: story begins (%s)\n", frame, t.to.c_str());
						seen_story = true;
					}
				}
				for (const auto &s : engine.vm.script_stack()) visited.insert(s.name);
				if (engine.text) {
					ore::MessageManager &mm = engine.text->msg();
					uint32_t h = 2166136261u;
					for (unsigned char c : mm.body) h = (h ^ c) * 16777619u;
					for (unsigned char c : mm.name) h = (h ^ c) * 16777619u;
					if (h != last_msg_hash || mm.used != last_used) {
						if (last_used >= 0) {
							++message_changes;
							if (!last_message.empty()) {
								unique_messages.insert(last_message);
								recent_messages.push_back(last_message);
								if (recent_messages.size() > 8) recent_messages.erase(recent_messages.begin());
							}
						}
						last_msg_hash = h;
						last_used = mm.used;
						last_activity = frame;
						std::string plain = ore::message_plain_text(mm.body, engine.encoding, false);
						last_message = platform.to_utf8(plain, engine.encoding);
						if (verbose && !last_message.empty())
							fprintf(stderr, "frame %d: %s: %s\n", frame,
							        platform.to_utf8(mm.name, engine.encoding).c_str(),
							        last_message.substr(0, 140).c_str());
					}
				}
				if (progress_every > 0 && frame > 0 && frame % progress_every == 0) {
					uint64_t rss = current_rss();
					rss_samples.push_back({frame, rss});
					const ore::ScriptBlob *current = engine.vm.current_script();
					fprintf(stderr, "[progress] frame=%d script=%s messages=%d choices=%zu rss=%.1fMiB\n", frame,
					        current ? current->name.c_str() : "-", message_changes, choices.size(),
					        double(rss) / (1024.0 * 1024.0));
				}
				if (frame - last_activity > stall_frames) {
					reason = "stalled";
					detail = "no story, text or choice activity";
					break;
				}
			}
			final_where = engine.vm.where(engine.vm.pc());
			if (frame >= max_frames) reason = "max_frames";
			if (reason == "not_started") reason = seen_story ? "ended_without_title" : "never_left_title";
			if (!shots_dir.empty() && engine.framebuffer().width() > 0) {
				write_png(engine.framebuffer(), shots_dir + "/final.png");
			}
			rss_samples.push_back({frame, current_rss()});
			for (int idx : {1, 2, 3, 4, 364, 367, 470, 474, 482, 565, 680, 681, 707, 708, 709, 710, 787, 791,
			                792, 793, 794, 795, 796, 797, 798, 799, 800, 801, 802}) {
				uint32_t addr = engine.vm.global_addr(idx);
				if (addr) final_globals[idx] = engine.vm.mem().rd32(addr);
			}
			if (!last_message.empty()) {
				unique_messages.insert(last_message);
				if (recent_messages.size() < 8) recent_messages.push_back(last_message);
			}
			if (!ok && !reported_failure) {
				fprintf(stderr, "playthrough FAILED (%s): %s at %s\n", reason.c_str(), detail.c_str(), final_where.c_str());
			}
		}
	}
	struct rusage usage {};
	getrusage(RUSAGE_SELF, &usage);
	std::string report;
	{
		std::ostringstream o;
		o << "{\n";
		o << "  \"ok\": " << (ok ? "true" : "false") << ",\n";
		o << "  \"reason\": \"" << json_escape(reason) << "\",\n";
		o << "  \"detail\": \"" << json_escape(detail) << "\",\n";
		o << "  \"chinese\": " << (chs ? "true" : "false") << ",\n";
		o << "  \"policy\": \"" << json_escape(policy) << "\",\n";
		o << "  \"frames\": " << frame << ",\n";
		o << "  \"clicks\": " << clicks << ",\n";
		o << "  \"messages\": " << message_changes << ",\n";
		o << "  \"unique_messages\": " << unique_messages.size() << ",\n";
		o << "  \"choices_made\": " << choices.size() << ",\n";
		o << "  \"final_where\": \"" << json_escape(final_where) << "\",\n";
		o << "  \"peak_rss_bytes\": " << uint64_t(usage.ru_maxrss) << ",\n";
		o << "  \"rss_samples\": [";
		for (size_t i = 0; i < rss_samples.size(); ++i) {
			if (i) o << ", ";
			o << "{\"frame\": " << rss_samples[i].first << ", \"bytes\": " << rss_samples[i].second << "}";
		}
		o << "],\n";
		o << "  \"final_globals\": {";
		bool first_global = true;
		for (const auto &kv : final_globals) {
			if (!first_global) o << ", ";
			o << "\"G" << kv.first << "\": " << kv.second;
			first_global = false;
		}
		o << "},\n";
		o << "  \"visited_scripts\": [";
		bool first = true;
		for (const auto &s : visited) {
			if (!first) o << ", ";
			o << "\"" << json_escape(s) << "\"";
			first = false;
		}
		o << "],\n";
		o << "  \"transitions\": [\n";
		for (size_t i = 0; i < transitions.size(); ++i) {
			o << "    {\"frame\": " << transitions[i].frame << ", \"from\": \"" << json_escape(transitions[i].from)
			  << "\", \"to\": \"" << json_escape(transitions[i].to) << "\"}" << (i + 1 < transitions.size() ? "," : "")
			  << "\n";
		}
		o << "  ],\n";
		o << "  \"choices\": [\n";
		for (size_t i = 0; i < choices.size(); ++i) {
			const ChoiceRecord &c = choices[i];
			o << "    {\"frame\": " << c.frame << ", \"script\": \"" << json_escape(c.script) << "\", \"where\": \""
			  << json_escape(c.where) << "\", \"selected\": " << c.selected << ", \"click\": [" << c.x << ", " << c.y
			  << "], \"options\": [";
			for (size_t k = 0; k < c.options.size(); ++k) {
				if (k) o << ", ";
				o << "{\"text\": \"" << json_escape(c.options[k]) << "\", \"enabled\": "
				  << (c.enabled[k] ? "true" : "false") << "}";
			}
			o << "]}" << (i + 1 < choices.size() ? "," : "") << "\n";
		}
		o << "  ],\n";
		o << "  \"recent_messages\": [";
		for (size_t i = 0; i < recent_messages.size(); ++i) {
			if (i) o << ", ";
			o << "\"" << json_escape(recent_messages[i]) << "\"";
		}
		o << "]\n}\n";
		report = o.str();
	}
	if (!report_path.empty()) {
		std::ofstream f(report_path);
		f << report;
	}
	printf("%s: %s (%d frames, %d choices, %d messages, %zu scripts, %.1fs simulated)\n", ok ? "PASS" : "FAIL",
	       reason.c_str(), frame, int(choices.size()), message_changes, visited.size(), double(frame) / 60.0);
	if (verbose || !ok) {
		for (const auto &c : choices) {
			fprintf(stderr, "  choice@%d %s: ", c.frame, c.where.c_str());
			for (size_t i = 0; i < c.options.size(); ++i)
				fprintf(stderr, "%s[%zu] %s", i ? " | " : "", i, c.options[i].c_str());
			fprintf(stderr, " => %d\n", c.selected);
		}
	}
	if (!temporary_save.empty()) {
		std::error_code ec;
		std::filesystem::remove_all(temporary_save, ec);
	}
	return ok ? 0 : 1;
}
