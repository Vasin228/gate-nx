#pragma once
// Strict reader and validator for the ABFG v6 instanced sector format.
// Ready for future deko3d multi-sector streaming; does not alter ABFG v5 runtime.
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>

namespace abfg6 {

constexpr uint32_t FormatBC1 = 1;
constexpr uint32_t FormatBC3 = 2;
constexpr uint32_t FormatRGBA8 = 3;

struct Header {
    char magic[4];
    uint32_t version;
    uint32_t flags;
    uint32_t sectorId;
    uint32_t meshCount;
    uint32_t instanceCount;
    uint32_t sectionCount;
    uint32_t materialCount;
    uint32_t textureCount;
    uint32_t vertexCount;
    uint32_t indexCount;
    uint32_t headerPad;
    uint64_t textureDataBytes;
    uint64_t reserved;
};
static_assert(sizeof(Header) == 64);

struct MeshDesc {
    uint32_t vertexOffset;
    uint32_t vertexCount;
    uint32_t indexOffset;
    uint32_t indexCount;
    uint32_t sectionOffset;
    uint32_t sectionCount;
};
static_assert(sizeof(MeshDesc) == 24);

struct SectionDesc {
    uint32_t indexOffset;
    uint32_t indexCount;
    uint32_t materialId;
};
static_assert(sizeof(SectionDesc) == 12);

struct InstanceDesc {
    uint32_t meshId;
    uint32_t componentId;
    uint32_t flags;
    uint32_t pad;
    float m[12]; // 3x4 row-major glTF meters transform
};
static_assert(sizeof(InstanceDesc) == 64);

struct MaterialDesc {
    int32_t textureId;
    uint32_t rgba;
    uint8_t alphaMode;
    uint8_t flags;
    uint16_t pad;
    uint32_t pad2;
};
static_assert(sizeof(MaterialDesc) == 16);

struct TextureDesc {
    uint64_t dataOffset;
    uint32_t dataSize;
    uint16_t width;
    uint16_t height;
    uint8_t format;
    uint8_t mipCount;
    uint16_t pad;
    uint32_t pad2;
};
static_assert(sizeof(TextureDesc) == 24);

struct Vertex {
    float px, py, pz;
    float nx, ny, nz;
    float u, v;
};
static_assert(sizeof(Vertex) == 32);

struct Sector {
    Header header{};
    std::vector<MeshDesc> meshes;
    std::vector<SectionDesc> sections;
    std::vector<InstanceDesc> instances;
    std::vector<MaterialDesc> materials;
    std::vector<TextureDesc> textures;
    std::vector<Vertex> vertices;
    std::vector<uint32_t> indices;
    std::vector<unsigned char> textureBlob;

    static uint32_t expectedTextureBytes(uint16_t w, uint16_t h, uint8_t fmt) {
        if (fmt == FormatRGBA8) return uint32_t(w) * h * 4u;
        uint32_t bx = (uint32_t(w) + 3u) / 4u;
        uint32_t by = (uint32_t(h) + 3u) / 4u;
        if (fmt == FormatBC1) return bx * by * 8u;
        if (fmt == FormatBC3) return bx * by * 16u;
        return 0u;
    }

    static uint32_t expectedMipChainBytes(uint16_t w, uint16_t h, uint8_t fmt, uint8_t mips) {
        uint32_t total = 0;
        uint16_t mw = w, mh = h;
        for (uint8_t m = 0; m < mips; ++m) {
            uint32_t b = expectedTextureBytes(mw, mh, fmt);
            if (!b) return 0u;
            total += b;
            mw = mw > 1 ? uint16_t(mw >> 1) : 1u;
            mh = mh > 1 ? uint16_t(mh >> 1) : 1u;
        }
        return total;
    }

    bool read(FILE* file) {
        if (!file || fread(&header, sizeof header, 1, file) != 1) return false;
        if (memcmp(header.magic, "ABFG", 4) != 0 || header.version != 6 || header.flags != 1 || header.headerPad != 0 || header.reserved != 0) {
            return false;
        }
        if (!header.sectorId || !header.meshCount || !header.instanceCount || !header.sectionCount ||
            !header.materialCount || !header.vertexCount || !header.indexCount || header.indexCount % 3) {
            return false;
        }
        if (header.meshCount > 200000 || header.instanceCount > 500000 || header.sectionCount > 1000000 ||
            header.materialCount > 200000 || header.textureCount > 50000 ||
            header.vertexCount > 4000000 || header.indexCount > 12000000 ||
            header.textureDataBytes > (512ull << 20)) {
            return false;
        }
        meshes.resize(header.meshCount);
        sections.resize(header.sectionCount);
        instances.resize(header.instanceCount);
        materials.resize(header.materialCount);
        textures.resize(header.textureCount);
        vertices.resize(header.vertexCount);
        indices.resize(header.indexCount);
        textureBlob.resize(size_t(header.textureDataBytes));

        if (fread(meshes.data(), sizeof(MeshDesc), header.meshCount, file) != header.meshCount ||
            fread(sections.data(), sizeof(SectionDesc), header.sectionCount, file) != header.sectionCount ||
            fread(instances.data(), sizeof(InstanceDesc), header.instanceCount, file) != header.instanceCount ||
            fread(materials.data(), sizeof(MaterialDesc), header.materialCount, file) != header.materialCount ||
            (header.textureCount && fread(textures.data(), sizeof(TextureDesc), header.textureCount, file) != header.textureCount) ||
            fread(vertices.data(), sizeof(Vertex), header.vertexCount, file) != header.vertexCount ||
            fread(indices.data(), sizeof(uint32_t), header.indexCount, file) != header.indexCount ||
            (header.textureDataBytes && fread(textureBlob.data(), 1, size_t(header.textureDataBytes), file) != size_t(header.textureDataBytes)) ||
            fgetc(file) != EOF || ferror(file)) {
            return false;
        }

        for (const auto& t : textures) {
            if (!t.width || !t.height || t.width > 4096 || t.height > 4096 || !t.mipCount || t.mipCount > 12 || t.pad || t.pad2) return false;
            uint32_t expected = expectedMipChainBytes(t.width, t.height, t.format, t.mipCount);
            if (!expected || t.dataSize != expected) return false;
            if (t.dataOffset > header.textureDataBytes || t.dataSize > header.textureDataBytes - t.dataOffset) return false;
            if ((t.dataOffset % 16u) != 0) return false;
        }
        for (const auto& mat : materials) {
            if (mat.textureId < -1 || mat.textureId >= int32_t(header.textureCount)) return false;
            if (mat.alphaMode > 2 || mat.pad || mat.pad2) return false;
        }
        for (const auto& m : meshes) {
            if (!m.vertexCount || !m.indexCount || (m.indexCount % 3) || !m.sectionCount) return false;
            if (m.vertexOffset > header.vertexCount || m.vertexCount > header.vertexCount - m.vertexOffset) return false;
            if (m.indexOffset > header.indexCount || m.indexCount > header.indexCount - m.indexOffset) return false;
            if (m.sectionOffset > header.sectionCount || m.sectionCount > header.sectionCount - m.sectionOffset) return false;
            uint32_t covered = 0;
            for (uint32_t s = 0; s < m.sectionCount; ++s) {
                const auto& sec = sections[m.sectionOffset + s];
                if (!sec.indexCount || (sec.indexCount % 3) || sec.materialId >= header.materialCount) return false;
                if (sec.indexOffset > m.indexCount || sec.indexCount > m.indexCount - sec.indexOffset) return false;
                covered += sec.indexCount;
            }
            if (covered != m.indexCount) return false;
            for (uint32_t k = 0; k < m.indexCount; ++k) {
                if (indices[m.indexOffset + k] >= m.vertexCount) return false;
            }
        }
        for (const auto& inst : instances) {
            if (inst.meshId >= header.meshCount || !inst.componentId || inst.pad) return false;
            if (inst.flags != 1 && inst.flags != 2) return false;
            for (float v : inst.m) {
                if (!std::isfinite(v) || std::fabs(v) > 100000.f) return false;
            }
        }
        for (const auto& v : vertices) {
            if (!std::isfinite(v.px) || !std::isfinite(v.py) || !std::isfinite(v.pz) ||
                !std::isfinite(v.nx) || !std::isfinite(v.ny) || !std::isfinite(v.nz) ||
                !std::isfinite(v.u) || !std::isfinite(v.v)) {
                return false;
            }
        }
        return true;
    }
};

} // namespace abfg6
