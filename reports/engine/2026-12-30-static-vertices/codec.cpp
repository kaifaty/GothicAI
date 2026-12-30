#include "vertex.h"
#include <iostream>
#include <stdexcept>
#include <algorithm>
int main() {
  using namespace Pilot;
  double maximum = 0;
  size_t count = 0;
  for (auto n : {encode(0, 0, 0), encode(NAN, 0, 0), encode(0, 1, INFINITY)})
    if (n != 0x80008000u || decode(n) != std::array<float, 3>{})
      throw std::runtime_error("sentinel");
  auto test = [&](float x, float y, float z) {
    auto code = encode(x, y, z);
    auto [a, b, c] = decode(code);
    double angle = std::atan2(std::hypot(double(y) * c - double(z) * b, double(z) * a - double(x) * c,
                                         double(x) * b - double(y) * a),
                              double(x) * a + double(y) * b + double(z) * c) *
                   180 / M_PI;
    if (!(angle <= 0.005 && std::abs(std::hypot(a, b, c) - 1) < 1e-4))
      throw std::runtime_error("direction");
    ++count;
    maximum = std::max(maximum, angle);
  };
  for (float s : {-1.f, 1.f}) {
    test(-0.f, -0.f, s);
    test(-0.f, s, -0.f);
    test(s, -0.f, -0.f);
    for (int i = -256; i <= 256; i++)
      for (int j = -256; j <= 256; j++) {
        float x = i / 256.f, y = j / 256.f;
        test(x, y, s);
        test(s, x, y);
        test(y, s, x);
      }
    for (float h : {-1e-7f, -0.f, 0.f, 1e-7f})
      for (int i = -256; i <= 256; i++) {
        float x = i / 256.f;
        test(h, x, s);
        test(x, h, s);
        test(s, x, h);
      }
  }
  std::cout << "normals=" << count << " max_angle=" << maximum << "\n";
}
