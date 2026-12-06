#include "RegisterViz.h"

#include <memory>

#include "VizModule.h"
#include "VizRegistry.h"

namespace expander {

std::unique_ptr<VizModule> makeGolViz();
std::unique_ptr<VizModule> makeDustViz();
std::unique_ptr<VizModule> makeScanViz();
std::unique_ptr<VizModule> makeCymaViz();
std::unique_ptr<VizModule> makeRainViz();
std::unique_ptr<VizModule> makeOffViz();
std::unique_ptr<VizModule> makeTopoViz();
std::unique_ptr<VizModule> makeTuringViz();
std::unique_ptr<VizModule> makeMetaViz();
std::unique_ptr<VizModule> makeXorViz();
std::unique_ptr<VizModule> makeHyperViz();
std::unique_ptr<VizModule> makeVoronoiViz();

void registerBuiltInVisualizers() {
    static bool done = false;
    if (done) return;
    done = true;
    VizRegistry::instance().registerViz("gol", "GOL", "CONWAY LIFE - MIDI+PEAKS", true, &makeGolViz);
    VizRegistry::instance().registerViz("dust", "DUST", "PARTICLE FLOCK - NOTES+BASS", true, &makeDustViz);
    VizRegistry::instance().registerViz("scan", "SCAN", "RUTT-ETRA 3D SCANLINES", true, &makeScanViz);
    VizRegistry::instance().registerViz("cyma", "CYMA", "LISSAJOUS + CYMATIC ORBIT", true, &makeCymaViz);
    VizRegistry::instance().registerViz("rain", "RAIN", "16-TRACK PIXEL CASCADE", true, &makeRainViz);
    VizRegistry::instance().registerViz("off", "OFF", "MINIMAL IDLE BASELINE", false, &makeOffViz);
    VizRegistry::instance().registerViz("topo", "TOPO", "ISOLINE TOPOGRAPHIC MAP", true, &makeTopoViz);
    VizRegistry::instance().registerViz("turing", "TURING", "GRAY-SCOTT REACTION-DIFFUSION", true, &makeTuringViz);
    VizRegistry::instance().registerViz("meta", "META", "MARCHING SQUARES METABALLS", true, &makeMetaViz);
    VizRegistry::instance().registerViz("xor", "XOR", "BOOLEAN XOR INTERFERENCE RINGS", true, &makeXorViz);
    VizRegistry::instance().registerViz("hyper", "HYPER", "4D TESSERACT WIREFRAME", true, &makeHyperViz);
    VizRegistry::instance().registerViz("voronoi", "VORO", "VORONOI FRACTURE MESH", true, &makeVoronoiViz);
}

}  // namespace expander