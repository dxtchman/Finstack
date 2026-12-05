// Reads NumPy .npy files (float32 or float16, C order): the sound map's projection and tag vectors.
#pragma once

#include <cstdint>
#include <cstring>
#include <fstream>
#include <string>
#include <vector>

namespace sidecar {

struct NpyArray {
    std::vector<size_t> shape;
    std::vector<float> data;
};

inline float halfToFloat(uint16_t h) {
    const uint32_t sign = (h >> 15) & 1, exp = (h >> 10) & 0x1F, man = h & 0x3FF;
    uint32_t f;
    if (exp == 0) {
        if (man == 0) f = sign << 31;
        else {
            int e = -1;
            uint32_t m = man;
            do { e++; m <<= 1; } while ((m & 0x400) == 0);
            f = (sign << 31) | (static_cast<uint32_t>(127 - 15 - e) << 23) | ((m & 0x3FF) << 13);
        }
    } else if (exp == 31) f = (sign << 31) | 0x7F800000 | (man << 13);
    else f = (sign << 31) | ((exp + 127 - 15) << 23) | (man << 13);
    float out;
    std::memcpy(&out, &f, 4);
    return out;
}

inline uint16_t floatToHalf(float v) {
    uint32_t f;
    std::memcpy(&f, &v, 4);
    const uint32_t sign = (f >> 16) & 0x8000;
    int exp = static_cast<int>((f >> 23) & 0xFF) - 127 + 15;
    uint32_t man = f & 0x7FFFFF;
    if (exp <= 0) {
        if (exp < -10) return static_cast<uint16_t>(sign);
        man |= 0x800000;
        const int shift = 14 - exp;
        uint32_t h = man >> shift;
        if ((man >> (shift - 1)) & 1) h++;
        return static_cast<uint16_t>(sign | h);
    }
    if (exp >= 31) return static_cast<uint16_t>(sign | 0x7C00);
    uint32_t h = sign | (static_cast<uint32_t>(exp) << 10) | (man >> 13);
    if (man & 0x1000) h++;  // round to nearest
    return static_cast<uint16_t>(h);
}

inline bool readNpy(const std::string& path, NpyArray& out) {
    std::ifstream in(path, std::ios::binary);
    char magic[6];
    if (!in.read(magic, 6) || std::memcmp(magic, "\x93NUMPY", 6) != 0) return false;
    unsigned char ver[2];
    in.read(reinterpret_cast<char*>(ver), 2);
    uint32_t len = 0;
    if (ver[0] == 1) {
        unsigned char l[2];
        in.read(reinterpret_cast<char*>(l), 2);
        len = l[0] | (l[1] << 8);
    } else {
        unsigned char l[4];
        in.read(reinterpret_cast<char*>(l), 4);
        len = l[0] | (l[1] << 8) | (l[2] << 16) | (static_cast<uint32_t>(l[3]) << 24);
    }
    std::string header(len, '\0');
    in.read(header.data(), len);
    const bool f2 = header.find("'<f2'") != std::string::npos, f4 = header.find("'<f4'") != std::string::npos;
    if (!f2 && !f4) return false;
    // Column-major (numpy saves a transposed matrix that way): read, then put in row-major order.
    const bool fortran = header.find("'fortran_order': True") != std::string::npos;
    const auto a = header.find('('), b = header.find(')');
    if (a == std::string::npos || b == std::string::npos) return false;
    out.shape.clear();
    size_t count = 1;
    std::string dims = header.substr(a + 1, b - a - 1);
    for (size_t p = 0; p < dims.size();) {
        while (p < dims.size() && (dims[p] == ' ' || dims[p] == ',')) p++;
        size_t q = p;
        while (q < dims.size() && dims[q] >= '0' && dims[q] <= '9') q++;
        if (q > p) {
            out.shape.push_back(std::stoul(dims.substr(p, q - p)));
            count *= out.shape.back();
        }
        p = q + 1;
    }
    out.data.resize(count);
    if (f4) {
        if (!in.read(reinterpret_cast<char*>(out.data.data()), static_cast<std::streamsize>(count * 4))) return false;
    } else {
        std::vector<uint16_t> half(count);
        if (!in.read(reinterpret_cast<char*>(half.data()), static_cast<std::streamsize>(count * 2))) return false;
        for (size_t i = 0; i < count; i++) out.data[i] = halfToFloat(half[i]);
    }
    if (fortran && out.shape.size() == 2) {
        const size_t r = out.shape[0], c = out.shape[1];
        std::vector<float> t(count);
        for (size_t i = 0; i < r; i++)
            for (size_t j = 0; j < c; j++) t[i * c + j] = out.data[j * r + i];
        out.data = std::move(t);
    } else if (fortran && out.shape.size() > 2) {
        return false;
    }
    return true;
}

} // namespace sidecar
