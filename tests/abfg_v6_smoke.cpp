#include "../src/cp111/abfg_v6.hpp"

using namespace abfg6;

static bool fixture(const char* path, bool corruptMagic, bool trailingByte) {
    FILE* f = std::fopen(path, "w+b");
    if (!f) return false;

    Header h{};
    std::memcpy(h.magic, corruptMagic ? "BAD!" : "ABFG", sizeof h.magic);
    h.version = 6;
    h.flags = h.sectorId = h.meshCount = h.instanceCount = h.sectionCount = h.materialCount = 1;
    h.vertexCount = h.indexCount = 3;
    const MeshDesc mesh{0, 3, 0, 3, 0, 1};
    const SectionDesc section{0, 3, 0};
    InstanceDesc instance{};
    instance.componentId = instance.flags = 1;
    const MaterialDesc material{-1, 0xffffffffu, 0, 0, 0, 0};
    const Vertex vertices[3]{};
    const uint32_t indices[]{0, 1, 2};

    const bool wrote = std::fwrite(&h, sizeof h, 1, f) == 1
        && std::fwrite(&mesh, sizeof mesh, 1, f) == 1
        && std::fwrite(&section, sizeof section, 1, f) == 1
        && std::fwrite(&instance, sizeof instance, 1, f) == 1
        && std::fwrite(&material, sizeof material, 1, f) == 1
        && std::fwrite(vertices, sizeof vertices, 1, f) == 1
        && std::fwrite(indices, sizeof indices, 1, f) == 1
        && (!trailingByte || std::fputc(0, f) != EOF);
    Sector sector;
    bool ok = false;
    if (wrote && std::fseek(f, 0, SEEK_SET) == 0) {
        const bool valid = sector.read(f);
        ok = corruptMagic || trailingByte ? !valid
                : valid && sector.vertices.size() == 3 && sector.indices.size() == 3;
    }
    const bool closed = std::fclose(f) == 0;
    return ok && closed;
}

int main(int argc, char** argv) {
    if (argc != 2) {
        std::fputs("Usage: abfg_v6_smoke <scratch-fixture-path>\n", stderr);
        return 2;
    }
    Sector missing;
    const bool ok = !missing.read(nullptr) && fixture(argv[1], false, false)
        && fixture(argv[1], true, false) && fixture(argv[1], false, true);
    std::puts(ok ? "ABFG v6 smoke: PASS (valid fixture, null input, bad magic, trailing byte)"
                 : "ABFG v6 smoke: FAIL");
    return ok ? 0 : 1;
}
