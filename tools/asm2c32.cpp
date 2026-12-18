// Outil hôte : assemble un .asm chip32 -> binaire story.c32
#include "chip32_assembler.h"
#include <fstream>
#include <sstream>
#include <iostream>
int main(int argc, char **argv) {
    if (argc < 3) { std::cerr << "usage: asm2c32 in.asm out.c32\n"; return 2; }
    std::ifstream f(argv[1]); std::stringstream ss; ss << f.rdbuf();
    Chip32::Assembler as; 
    if (!as.Parse(ss.str())) { std::cerr << "parse error\n"; return 1; }
    std::vector<uint8_t> prog; Chip32::Result r;
    if (!as.BuildBinary(prog, r)) { std::cerr << "build error\n"; return 1; }
    std::ofstream o(argv[2], std::ios::binary);
    o.write((const char*)prog.data(), prog.size());
    std::cerr << "ok: " << prog.size() << " bytes -> " << argv[2] << "\n";
    return 0;
}
