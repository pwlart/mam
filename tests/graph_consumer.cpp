#include "core/Graph.hpp"

#include "core/MeterNode.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

// This executable links only mam_core. Including Graph's public header first
// must suffice for its owned types; no factory, aggregate or device library
// may hide missing definitions or dependencies after the compiled extraction.
static_assert(std::is_move_constructible_v<Graph>);
static_assert(std::is_move_assignable_v<Graph>);

namespace {
void require(bool condition, const char* message) {
  if (!condition) throw std::runtime_error(message);
}

class LiteralStereoNode final : public Node {
public:
  const char* name() const override { return "literal-stereo"; }
  void setRandomSeed(uint32_t value) override { seed = value; ++seedWrites; }
  void prepare(double, uint32_t) override { reset(); }
  void reset() override { amplitude_ = 0.5f; }
  void process(ProcessContext ctx, float* output, uint32_t channels) override {
    for (uint32_t frame = 0; frame < ctx.frames; ++frame)
      for (uint32_t channel = 0; channel < channels; ++channel)
        output[static_cast<size_t>(frame) * channels + channel] =
            channel % 2 == 0 ? amplitude_ : -amplitude_;
  }
  void handleEvent(const Command& command) override { amplitude_ = command.value; }
  uint32_t seed = 0;
  unsigned seedWrites = 0;

private:
  float amplitude_ = 0.5f;
};

constexpr const char* sourceId = "s";
constexpr const char* meterId =
    "meter-with-an-id-longer-than-small-string-storage-for-move-lookup";
constexpr ProcessContext context{48000.0, 4, 0};
using Output = std::array<float, 8>;
using Status = Graph::PreparedProcessStatus;

void expectStereo(const Output& output, float left) {
  const Output expected{left, -left, left, -left, left, -left, left, -left};
  require(output == expected, "Graph changed literal routed PCM");
}

Command levelCommand(const char* target, float value) {
  Command command;
  command.nodeId = target;
  command.type = CommandType::SetParam;
  command.value = value;
  return command;
}

void configure(Graph& graph) {
  auto generator = std::make_unique<LiteralStereoNode>();
  auto* observed = generator.get();
  graph.addNode(sourceId, std::move(generator)); // Public default stream ID.
  graph.addNode(meterId, std::make_unique<MeterNode>(sourceId), "meter-stream");
  graph.setRandomSeed(91, "consumer-scope");
  require(observed->seedWrites == 2 && observed->seed != 0,
          "Graph did not configure the owned node's random stream");

  // Source amplitude .5, a half-gain wet route, and a quarter dry send.
  // Mixer scales the wet meter by .5, then the whole sum by .5: L/R = +/-.125.
  graph.setConnections({{sourceId, meterId, 50.0f, 25.0f, 0, 0}});
  NodeSpec source;
  source.id = sourceId;
  source.ports.outputs.push_back({0, "out", "audio", 2, "main"});
  NodeSpec meter;
  meter.id = meterId;
  meter.ports.inputs.push_back({0, "in", "audio", 2, "main"});
  graph.setPortDescriptors({source, meter});
  graph.setMixer(std::make_unique<MixerNode>(
      std::vector<MixerChannel>{{meterId, 0.5f}}, 0.5f, false));
  graph.enableStats(true);
  graph.enableCpuStats(true);
  graph.enableTrace(nullptr); // Disabled trace flush must not create a file.
  graph.flushTrace();

  graph.ensureTopology();
  require(graph.nodeCount() == 2 && graph.nodeIdAt(0) == sourceId &&
          graph.nodeAt(0) == observed, "Graph lost node ownership/order");
  require(graph.getDeclaredInChannels(1, 0) == 2 &&
          graph.getDeclaredOutChannels(0, 0) == 2, "Port declarations were lost");
  std::vector<Graph::EdgeInfo> edges;
  graph.getUpstreamEdgeInfos(1, edges);
  require(edges.size() == 1 && edges[0].fromIndex == 0 && edges[0].gain == 0.5f &&
          edges[0].fromPort == 0 && edges[0].toPort == 0, "Topology route changed");
  const std::array<float, 2> samples{0.5f, -0.5f};
  std::vector<float> accumulated(2, 0.0f);
  graph.accumulateEdge(samples.data(), accumulated, 1, 2, 2, 2, 0.5f);
  require(accumulated == std::vector<float>{0.25f, -0.25f}, "Public edge accumulation changed");
  require(graph.hasMixer() && graph.mixerMasterGain() == 0.5f &&
          !graph.mixerSoftClipEnabled() && graph.mixerGainForId(meterId) == 0.5f,
          "Mixer settings changed");
  size_t visited = 0;
  graph.forEachNode([&](const std::string& id, Node&) {
    require(id == sourceId || id == meterId, "Unexpected node ID");
    ++visited;
  });
  require(visited == 2, "Node iteration missed an owned node");
}

void checkOrdinaryAndPrepared(Graph& graph) {
  Output output{};
  graph.prepare(48000.0, 4);
  graph.reset();
  graph.process(context, output.data(), 2);
  expectStereo(output, 0.125f);
  const auto meters = graph.getNodeMeters(2);
  require(meters.size() == 2 && meters[0].id == sourceId && meters[1].id == meterId,
          "Graph meter identities changed");
  require(std::abs(meters[0].peakDb - (-6.020599913279624)) < 1e-10 &&
          std::abs(meters[1].rmsDb - (-12.041199826559248)) < 1e-10,
          "Graph meter levels changed");
  const auto cpu = graph.getCpuSummary();
  const auto perNodeCpu = graph.getPerNodeCpu();
  require(cpu.blocks == 1 && std::isfinite(cpu.avgMs) && cpu.avgMs >= 0 &&
          perNodeCpu.size() == 2 && perNodeCpu[0].id == sourceId &&
          perNodeCpu[1].id == meterId, "Graph diagnostic observation changed");

  graph.prepareRealtime(48000.0, 4, 2);
  require(graph.processPrepared(context, output, 2) == Status::Ok,
          "Prepared graph did not render");
  expectStereo(output, 0.125f);
  require(graph.handlePreparedEvent(levelCommand(sourceId, 0.25f)),
          "Prepared event lookup missed the short ID");
  require(graph.processPrepared(context, output, 2) == Status::Ok,
          "Prepared graph failed after an event");
  expectStereo(output, 0.0625f);

  graph.prepare(48000.0, 4); // Ordinary preparation invalidates the cached plan.
  output.fill(1.0f);
  require(graph.processPrepared(context, output, 2) == Status::NotPrepared &&
          std::all_of(output.begin(), output.end(), [](float x) { return x == 0; }),
          "Invalidated prepared graph did not reject and silence");
  require(!graph.handlePreparedEvent(levelCommand(sourceId, 1.0f)),
          "Invalidated event target remained available");
  graph.prepareRealtime(48000.0, 4, 2);
}

void checkMovedPrepared(Graph& graph, float level, float expectedLeft) {
  require(graph.handlePreparedEvent(levelCommand(sourceId, level)),
          "Moved graph lost short-ID event lookup");
  require(graph.handlePreparedEvent(levelCommand(meterId, level)),
          "Moved graph lost long-ID event lookup");
  require(!graph.handlePreparedEvent(levelCommand("missing", level)),
          "Moved graph accepted an unknown target");
  Output output{};
  require(graph.processPrepared(context, output, 2) == Status::Ok,
          "Moved prepared graph failed to render");
  expectStereo(output, expectedLeft);
}
}

int main() {
  try {
    auto original = std::make_unique<Graph>();
    configure(*original);
    checkOrdinaryAndPrepared(*original);

    auto constructed = std::make_unique<Graph>(std::move(*original));
    original.reset(); // Any target view borrowed from the old object is now unsafe.
    checkMovedPrepared(*constructed, 0.75f, 0.1875f);

    Graph assigned;
    assigned.addNode("discarded", std::make_unique<LiteralStereoNode>());
    assigned.prepareRealtime(48000.0, 4, 2);
    assigned = std::move(*constructed);
    constructed.reset(); // Test the destination after both source owners are gone.
    require(!assigned.handlePreparedEvent(levelCommand("discarded", 1.0f)),
            "Move assignment retained the destination's obsolete targets");
    checkMovedPrepared(assigned, 0.25f, 0.0625f);
    assigned.reset();
    Output output{};
    require(assigned.processPrepared(context, output, 2) == Status::Ok,
            "Reset invalidated the moved prepared graph");
    expectStereo(output, 0.125f);
  } catch (const std::exception& error) {
    std::cerr << "Graph consumer: " << error.what() << '\n';
    return 1;
  }
}
