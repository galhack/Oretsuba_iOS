// Reference-frame prep and pixel comparison for visual verification.
// Build with the vendored stb headers:
//   clang++ -std=c++17 -O2 -w -Iengine/third_party \
//       tools/visual_reference/imgref.cpp -o build/visual-ref/tools/imgref
//
//   imgref crop REF.png OUT.png [offset_x offset_y]   (defaults 4 60)
//   imgref compare REF.png HOST.png OUTDIR NAME
//   imgref upscale IN.png OUT.png FACTOR
//
// REF.png is a CrossOver window capture on a 2x Retina display. crop takes
// the 1600x1200 client pixels at (offset_x, offset_y), averages each 2x2
// block and writes the resulting 800x600 reference. compare reports grayscale
// independent RGB mean absolute error and writes a 4x amplified difference PNG.
#define STB_IMAGE_IMPLEMENTATION
#include "stb_image.h"
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "stb_image_write.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

using namespace std;

struct Img {
	int w = 0, h = 0;
	vector<unsigned char> p;
};

static Img load(const char *path) {
	int w = 0, h = 0, n = 0;
	unsigned char *d = stbi_load(path, &w, &h, &n, 4);
	if (!d) {
		fprintf(stderr, "cannot load %s\n", path);
		exit(2);
	}
	Img im{w, h, vector<unsigned char>(d, d + size_t(w) * h * 4)};
	stbi_image_free(d);
	return im;
}

static void save(const char *path, const Img &im) {
	if (!stbi_write_png(path, im.w, im.h, 4, im.p.data(), im.w * 4)) {
		fprintf(stderr, "cannot save %s\n", path);
		exit(2);
	}
}

static Img client_from_ref(const Img &src, int ox, int oy) {
	Img out;
	out.w = 800;
	out.h = 600;
	out.p.resize(size_t(out.w) * out.h * 4);
	for (int y = 0; y < out.h; ++y)
		for (int x = 0; x < out.w; ++x) {
			int sum[4] = {0, 0, 0, 0};
			for (int dy = 0; dy < 2; ++dy)
				for (int dx = 0; dx < 2; ++dx) {
					const unsigned char *s = &src.p[(size_t(oy + y * 2 + dy) * src.w + ox + x * 2 + dx) * 4];
					for (int c = 0; c < 4; ++c) sum[c] += s[c];
				}
			unsigned char *d = &out.p[(size_t(y) * out.w + x) * 4];
			for (int c = 0; c < 4; ++c) d[c] = static_cast<unsigned char>((sum[c] + 2) / 4);
		}
	return out;
}

static Img upscale(const Img &src, int factor) {
	Img out;
	out.w = src.w * factor;
	out.h = src.h * factor;
	out.p.resize(size_t(out.w) * out.h * 4);
	for (int y = 0; y < out.h; ++y)
		for (int x = 0; x < out.w; ++x) {
			const unsigned char *s = &src.p[(size_t(y / factor) * src.w + x / factor) * 4];
			memcpy(&out.p[(size_t(y) * out.w + x) * 4], s, 4);
		}
	return out;
}

struct Stats {
	const char *name;
	int y0, y1;
	double mae[3] = {0, 0, 0};  // signed mean (reference - host)
	double abs_sum[3] = {0, 0, 0};
	int max_diff = 0;
	size_t count = 0, within3 = 0, within8 = 0;
};

static void print_stats(const Stats &s) {
	double mean = 0, bias[3] = {0, 0, 0};
	for (int c = 0; c < 3; ++c) {
		mean += s.abs_sum[c] / (3.0 * s.count);
		bias[c] = s.mae[c] / s.count;
	}
	printf("%-14s MAE_RGB=(%.3f,%.3f,%.3f) mean=%.4f bias_RGB=(%.3f,%.3f,%.3f) "
	       "max=%d <=3:%.1f%% <=8:%.1f%%\n",
	       s.name, s.abs_sum[0] / s.count, s.abs_sum[1] / s.count, s.abs_sum[2] / s.count, mean,
	       bias[0], bias[1], bias[2], s.max_diff, 100.0 * s.within3 / s.count, 100.0 * s.within8 / s.count);
}

int main(int argc, char **argv) {
	if (argc < 2) {
		fprintf(stderr, "usage: imgref crop|compare|upscale ...\n");
		return 2;
	}
	string mode = argv[1];
	if (mode == "crop" && argc >= 4) {
		Img r = load(argv[2]);
		int ox = argc > 4 ? atoi(argv[4]) : 4;
		int oy = argc > 5 ? atoi(argv[5]) : 60;
		if (r.w < ox + 1600 || r.h < oy + 1200) {
			fprintf(stderr, "reference %dx%d does not contain a 1600x1200 client at %d,%d\n", r.w, r.h, ox, oy);
			return 2;
		}
		save(argv[3], client_from_ref(r, ox, oy));
		printf("cropped %s %dx%d -> %s 800x600\n", argv[2], r.w, r.h, argv[3]);
		return 0;
	}
	if (mode == "upscale" && argc >= 5) {
		save(argv[3], upscale(load(argv[2]), atoi(argv[4])));
		return 0;
	}
	if (mode == "compare" && argc >= 5) {
		Img ref = load(argv[2]), host = load(argv[3]);
		if (ref.w != host.w || ref.h != host.h) {
			fprintf(stderr, "size mismatch %dx%d vs %dx%d\n", ref.w, ref.h, host.w, host.h);
			return 2;
		}
		string dir = argv[4];
		string name = argc > 5 ? argv[5] : "compare";
		Img diff{ref.w, ref.h, vector<unsigned char>(size_t(ref.w) * ref.h * 4, 255)};
		Stats all{"full 800x600", 0, ref.h};
		Stats graphics{"graphics<425", 0, min(ref.h, 425)};
		Stats ui{"UI/text>=425", min(ref.h, 425), ref.h};
		for (int y = 0; y < ref.h; ++y)
			for (int x = 0; x < ref.w; ++x) {
				size_t p = (size_t(y) * ref.w + x) * 4;
				int md = 0, d[3];
				for (int c = 0; c < 3; ++c) {
					int diff_v = int(host.p[p + c]) - int(ref.p[p + c]);  // reference - host
					d[c] = abs(diff_v);
					md = max(md, d[c]);
					diff.p[p + c] = static_cast<unsigned char>(min(255, d[c] * 4));
				}
				diff.p[p + 3] = 255;
				for (Stats *s : {&all, &graphics, &ui}) {
					if (y < s->y0 || y >= s->y1) continue;
					++s->count;
					for (int c = 0; c < 3; ++c) {
						s->mae[c] += -d[c] * (host.p[p + c] < ref.p[p + c] ? -1 : 1);
						s->abs_sum[c] += d[c];
					}
					s->max_diff = max(s->max_diff, md);
					if (md <= 3) ++s->within3;
					if (md <= 8) ++s->within8;
				}
			}
		save((dir + "/" + name + "-diff.png").c_str(), diff);
		printf("compare %s: %s vs %s (%dx%d)\n", name.c_str(), argv[2], argv[3], ref.w, ref.h);
		print_stats(all);
		print_stats(graphics);
		print_stats(ui);
		return 0;
	}
	fprintf(stderr, "bad arguments\n");
	return 2;
}
