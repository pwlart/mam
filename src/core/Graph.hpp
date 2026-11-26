#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>
#include <memory>
#include <functional>
#include <string>
#include "Node.hpp"
#include "MixerNode.hpp"
#include "GraphConfig.hpp"
#include <unordered_map>
#include <unordered_set>
#include <chrono>
#include <span>
#include <string_view>
#include <limits>

class DelayNode;
class CompressorNode;
class MeterNode;

class Graph {
public:
  // Configuration only, while processing is stopped. A separate local stream
  // key keeps a session's routing prefix from changing its random identity.
  void addNode(std::string id, std::unique_ptr<Node> node, std::string randomStreamId = {});
  // Stopped-engine configuration: zero selects each instrument's documented
  // default stream. Reseeding rewinds RNGs and requires realtime preparation.
  // This does not reset unrelated DSP, parameter or modulation state.
  void setRandomSeed(uint32_t root, std::string scope = {});
  void setMixer(std::unique_ptr<MixerNode> mixer);
  void setConnections(const std::vector<GraphSpec::Connection>& conns);
  // Optional: provide per-node port descriptors parsed from JSON for validation/adaptation
  void setPortDescriptors(const std::vector<NodeSpec>& nodeSpecs);

  // Iterate nodes with their ids (read-only access to Node&). Not realtime-safe to mutate graph.
  void forEachNode(const std::function<void(const std::string&, Node&)>& fn);

  // Topo-scheduler facing minimal API
  size_t nodeCount() const { return nodes_.size(); }
  const std::string& nodeIdAt(size_t idx) const { return nodes_[idx].id; }
  Node* nodeAt(size_t idx) { return nodes_[idx].node.get(); }
  void ensureTopology();
  struct EdgeInfo { size_t fromIndex; float gain; uint32_t fromPort; uint32_t toPort; };
  void getUpstreamEdgeInfos(size_t nodeIndex, std::vector<EdgeInfo>& out) const;
  uint32_t getDeclaredInChannels(size_t nodeIndex, uint32_t toPort) const;
  uint32_t getDeclaredOutChannels(size_t nodeIndex, uint32_t fromPort) const;
  // Accumulate an edge contribution with channel adaptation
  void accumulateEdge(const float* src, std::vector<float>& dst,
                      uint32_t frames, uint32_t graphCh,
                      uint32_t srcDeclared, uint32_t dstDeclared,
                      float gain);
  bool hasMixer() const { return static_cast<bool>(mixer_); }
  float mixerMasterGain() const { return mixer_ ? mixer_->masterGain() : 1.0f; }
  bool mixerSoftClipEnabled() const { return mixer_ ? mixer_->softClip() : true; }
  float mixerGainForId(const std::string& id) const;

  enum class PreparedProcessStatus {
    Ok, NotPrepared, InvalidLayout, CapacityExceeded, InvalidContext, NodeFailure
  };

  // Opt-in preparation/processing boundary. Graph routing uses no allocations
  // during processPrepared; Node implementations retain their own obligations.
  // Structural edits and ordinary prepare() invalidate this plan. All edits,
  // prepare/reset and diagnostics configuration require a stopped processor.
  // Mutable Node access cannot be tracked: storage/configuration changes or
  // direct Node::prepare calls require another Graph::prepareRealtime call.
  // Preparation starts fresh DSP state; zero-frame calls are no-ops, and an
  // empty prepared graph produces silence. Never mutate concurrently.
  void prepareRealtime(double sampleRate, uint32_t maxFrames, uint32_t channels);
  PreparedProcessStatus processPrepared(ProcessContext ctx, std::span<float> output,
                                       uint32_t channels) noexcept;
  // Resolves a stable prepared target without constructing strings or scanning
  // every node. Returns false when unprepared, unknown, or the node throws.
  bool handlePreparedEvent(const Command& command) noexcept;

  void prepare(double sampleRate, uint32_t maxBlock);

  void reset();

  void process(ProcessContext ctx, float* interleavedOut, uint32_t channels);

private:
  struct PreparedRoute {
    size_t fromIndex;
    size_t portIndex;
    uint32_t sourceChannels;
    uint32_t destinationChannels;
    float gain;
  };
  struct PreparedNode {
    Node* node = nullptr;
    DelayNode* delay = nullptr;
    CompressorNode* compressor = nullptr;
    MeterNode* meter = nullptr;
    std::vector<std::vector<float>> ports;
    std::vector<PreparedRoute> routes;
    std::vector<float> output;
    size_t mainPort = std::numeric_limits<size_t>::max();
    size_t sidechainPort = std::numeric_limits<size_t>::max();
    float mixGain = 0.0f;
  };
  struct PreparedDrySend { size_t fromIndex; float gain; };
  struct PreparedGraphState {
    double sampleRate = 0;
    uint32_t maxFrames = 0;
    uint32_t channels = 0;
    std::vector<size_t> order;
    std::vector<PreparedNode> nodes;
    std::vector<PreparedDrySend> drySends;
    std::vector<float> silence;
    std::unordered_map<std::string_view, size_t> targets;
  };
  PreparedGraphState prepared_;
  bool preparedValid_ = false;
  void processPreparedValid(ProcessContext ctx, float* output, uint32_t channels);

  struct NodeEntry {
    std::string id;
    std::unique_ptr<Node> node;
    std::string randomStreamId;
  };
  std::vector<NodeEntry> nodes_{};
  uint32_t randomSeed_ = 0;
  std::string randomScope_;
  std::unique_ptr<MixerNode> mixer_{};
  std::vector<float> temp_{};
  std::vector<GraphSpec::Connection> connections_{};
  std::vector<std::vector<float>> outBuffers_{};
  std::vector<float> work_{};
  std::vector<float> scWork_{};

  struct UpEdge { size_t fromIndex; float gain; uint32_t fromPort; uint32_t toPort; };
  std::unordered_map<size_t, std::vector<UpEdge>> upstream_{};
  std::unordered_map<size_t, std::vector<size_t>> downstream_{};
  std::vector<size_t> topoOrder_{};
  std::vector<size_t> insertionOrder_{};
  bool topoDirty_ = false;
  std::unordered_set<std::string> mixerInputIds_{}; // for dry-tap suppression
  // Port descriptors (channel counts); 0 means "match graph channels"
  std::unordered_map<size_t, std::unordered_map<uint32_t, uint32_t>> inPortChannels_{};
  std::unordered_map<size_t, std::unordered_map<uint32_t, uint32_t>> outPortChannels_{};
  std::unordered_map<std::string, size_t> idToIndex_{};

  // Per-node meters (accumulated across processing until reset)
  bool statsEnabled_ = false;
  struct NodeAccum { double peak = 0.0; long double sumSq = 0.0L; uint64_t count = 0; };
  std::vector<NodeAccum> nodeAccums_{};
  // CPU stats
  bool cpuStatsEnabled_ = false;
  long double cpuNsSum_ = 0.0L; double cpuNsMax_ = 0.0; double cpuPctSum_ = 0.0; double cpuPctMax_ = 0.0; uint64_t cpuBlocks_ = 0; uint64_t cpuOverruns_ = 0;
  std::vector<long double> nodeNsSum_{}; std::vector<double> nodeNsMax_{}; std::vector<uint64_t> nodeCalls_{};

  // Optional performance trace (Chrome trace JSON events)
  bool traceEnabled_ = false;
  std::string tracePath_{};
  struct TraceEvt { std::string name; double ts_us; double dur_us; };
  std::vector<TraceEvt> trace_{};
  std::chrono::steady_clock::time_point traceEpoch_{};

  void initStats();
  void accumulateStats(size_t nodeIdx, const float* interleaved, uint32_t frames, uint32_t channels);

public:
  void enableStats(bool on);
  void enableCpuStats(bool on);
  void enableTrace(const char* path);
  void flushTrace();
  struct NodeMeter { std::string id; double peakDb; double rmsDb; };
  std::vector<NodeMeter> getNodeMeters(uint32_t /*channels*/) const;

  struct CpuSummary { double avgMs; double maxMs; double avgPercent; double maxPercent; uint64_t blocks; uint64_t overruns; };
  CpuSummary getCpuSummary() const;
  struct NodeCpu { std::string id; double avgUs; double maxUs; };
  std::vector<NodeCpu> getPerNodeCpu() const;

  void rebuildTopology();

private:
  // Adapt src declared channels to dst declared channels within a graph that runs at 'graphCh' channels
  // and accumulate into dst buffer with gain. Declared channel count 0 means "graph default".
  void adaptAndAccumulate(const float* src, std::vector<float>& dst,
                          uint32_t frames, uint32_t graphCh,
                          uint32_t srcDeclared, uint32_t dstDeclared,
                          float gain);
};
