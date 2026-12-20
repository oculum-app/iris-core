// iris_mandala_cli eye.ppm out_prefix cx cy irisR pupilR [petals]  -> out_prefix.svg, .features.json, .ppm (raster)
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <sstream>
#include <vector>

#include "iris/iris_mandala.h"

int main(int argc, char** argv) {
    if (argc < 7) { std::fprintf(stderr, "usage: iris_mandala_cli eye.ppm out_prefix cx cy irisR pupilR [petals]\n"); return 2; }
    std::ifstream f(argv[1], std::ios::binary);
    std::string magic; int w, h, mx;
    f >> magic >> w >> h >> mx;
    if (magic != "P6" || mx != 255) { std::fprintf(stderr, "need binary PPM (P6)\n"); return 2; }
    f.get();
    std::vector<uint8_t> rgb(size_t(w) * h * 3);
    f.read(reinterpret_cast<char*>(rgb.data()), std::streamsize(rgb.size()));
    IrisMandalaImage img{rgb.data(), w, h, w * 3, IRIS_MANDALA_FMT_RGB};
    IrisMandalaGeometry g{std::atof(argv[3]), std::atof(argv[4]), std::atof(argv[5]), std::atof(argv[6])};
    int err = 0;
    IrisMandala* m = iris_mandala_from_image(&img, &g, argc > 7 ? std::atoi(argv[7]) : 32, &err);
    if (!m) { std::fprintf(stderr, "error %d\n", err); return 1; }
    std::string p = argv[2];
    std::ofstream(p + ".svg") << iris_mandala_svg(m, 1024);
    std::ofstream(p + ".features.json") << iris_mandala_features_json(m);
    std::vector<uint8_t> out(1024 * 1024 * 4);
    iris_mandala_render_rgba(m, 1024, 0, out.data());
    std::ofstream pp(p + ".ppm", std::ios::binary);
    pp << "P6\n1024 1024\n255\n";
    for (size_t i = 0; i < out.size(); i += 4) pp.write(reinterpret_cast<char*>(&out[i]), 3);
    iris_mandala_destroy(m);
    return 0;
}
