#include "Graph.hpp"

#include "CompressorNode.hpp"
#include "DelayNode.hpp"
#include "MeterNode.hpp"
#include "Random.hpp"
#include "SpectralDuckerNode.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <stdexcept>
#include <utility>

void Graph::addNode(std::string id, std::unique_ptr<Node> node, std::string randomStreamId) {
  preparedValid_ = false;
  if (randomStreamId.empty()) randomStreamId = id;
  if (node) node->setRandomSeed(mam::random::deriveNodeSeed(
      randomSeed_, randomScope_, randomStreamId));
  nodes_.push_back(NodeEntry{std::move(id), std::move(node), std::move(randomStreamId)});
  topoDirty_ = true;
}

void Graph::setRandomSeed(uint32_t root, std::string scope) {
  preparedValid_ = false;
  randomSeed_ = root;
  randomScope_ = std::move(scope);
  for (auto& entry : nodes_) {
    if (entry.node) entry.node->setRandomSeed(mam::random::deriveNodeSeed(
        randomSeed_, randomScope_, entry.randomStreamId));
  }
}

void Graph::setMixer(std::unique_ptr<MixerNode> mixer) {
  preparedValid_ = false;
  mixer_ = std::move(mixer);
  mixerInputIds_.clear();
  if (mixer_) {
    for (const auto& ch : mixer_->channels()) mixerInputIds_.insert(ch.id);
  }
}

void Graph::setConnections(const std::vector<GraphSpec::Connection>& conns) {
  preparedValid_ = false;
  connections_ = conns;
  topoDirty_ = true;
}

void Graph::setPortDescriptors(const std::vector<NodeSpec>& nodeSpecs) {
  preparedValid_ = false;
  inPortChannels_.clear(); outPortChannels_.clear(); idToIndex_.clear();
  for (size_t i = 0; i < nodes_.size(); ++i) idToIndex_[nodes_[i].id] = i;
  for (const auto& ns : nodeSpecs) {
    auto it = idToIndex_.find(ns.id);
    if (it == idToIndex_.end()) continue;
    const size_t idx = it->second;
    for (const auto& ip : ns.ports.inputs) inPortChannels_[idx][ip.index] = ip.channels;
    for (const auto& op : ns.ports.outputs) outPortChannels_[idx][op.index] = op.channels;
  }
}

void Graph::forEachNode(const std::function<void(const std::string&, Node&)>& fn) {
  for (auto& e : nodes_) fn(e.id, *e.node);
}

void Graph::ensureTopology() { if (topoDirty_ || (topoOrder_.empty() && insertionOrder_.empty())) rebuildTopology(); }

void Graph::getUpstreamEdgeInfos(size_t nodeIndex, std::vector<EdgeInfo>& out) const {
  out.clear();
  auto it = upstream_.find(nodeIndex);
  if (it == upstream_.end()) return;
  out.reserve(it->second.size());
  for (const auto& e : it->second) out.push_back(EdgeInfo{e.fromIndex, e.gain, e.fromPort, e.toPort});
}

uint32_t Graph::getDeclaredInChannels(size_t nodeIndex, uint32_t toPort) const {
  auto itN = inPortChannels_.find(nodeIndex);
  if (itN != inPortChannels_.end()) {
    auto itP = itN->second.find(toPort);
    if (itP != itN->second.end()) return itP->second;
  }
  return 0u;
}

uint32_t Graph::getDeclaredOutChannels(size_t nodeIndex, uint32_t fromPort) const {
  auto itN = outPortChannels_.find(nodeIndex);
  if (itN != outPortChannels_.end()) {
    auto itP = itN->second.find(fromPort);
    if (itP != itN->second.end()) return itP->second;
  }
  return 0u;
}

void Graph::accumulateEdge(const float* src, std::vector<float>& dst,
                    uint32_t frames, uint32_t graphCh,
                    uint32_t srcDeclared, uint32_t dstDeclared,
                    float gain) {
  adaptAndAccumulate(src, dst, frames, graphCh, srcDeclared, dstDeclared, gain);
}

float Graph::mixerGainForId(const std::string& id) const {
  if (!mixer_) return 0.0f;
  for (const auto& ch : mixer_->channels()) if (ch.id == id) return ch.gain;
  return 0.0f;
}

void Graph::prepare(double sampleRate, uint32_t maxBlock) {
  preparedValid_ = false;
  for (auto& e : nodes_) e.node->prepare(sampleRate, maxBlock);
  if (statsEnabled_) initStats();
  if (traceEnabled_ && traceEpoch_ == std::chrono::steady_clock::time_point{}) {
    traceEpoch_ = std::chrono::steady_clock::now();
  }
}

void Graph::reset() {
  for (auto& e : nodes_) e.node->reset();
}

void Graph::process(ProcessContext ctx, float* interleavedOut, uint32_t channels) {
  if (nodes_.empty()) return;
  const auto tBlockStart = cpuStatsEnabled_ ? std::chrono::steady_clock::now() : std::chrono::steady_clock::time_point{};
  if (topoDirty_ || (topoOrder_.empty() && insertionOrder_.empty())) rebuildTopology();
  const size_t total = static_cast<size_t>(ctx.frames) * channels;
  if (outBuffers_.size() != nodes_.size()) outBuffers_.assign(nodes_.size(), std::vector<float>());
  if (work_.size() != total) work_.assign(total, 0.0f);

  // Process nodes by topo order; if empty, fall back to insertion order
  const std::vector<size_t>& order = topoOrder_.empty() ? insertionOrder_ : topoOrder_;
  // Prepare buffers
  for (size_t idx = 0; idx < nodes_.size(); ++idx) {
    auto& buf = outBuffers_[idx];
    if (buf.size() != total) buf.assign(total, 0.0f); else std::fill(buf.begin(), buf.end(), 0.0f);
  }

  for (size_t ni : order) {
    const auto tNodeStart = (cpuStatsEnabled_ || traceEnabled_) ? std::chrono::steady_clock::now() : std::chrono::steady_clock::time_point{};
    // Sum upstream edges into work_, honoring toPort (future multi-port semantics)
    std::fill(work_.begin(), work_.end(), 0.0f);
    auto upIt = upstream_.find(ni);
    // Optional: collect per-port sums
    std::unordered_map<uint32_t, std::vector<float>> portSums;
    if (upIt != upstream_.end()) {
      for (const auto& u : upIt->second) {
        const auto& src = outBuffers_[u.fromIndex];
        const float g = u.gain;
        auto& buf = portSums[u.toPort];
        if (buf.size() != total) buf.assign(total, 0.0f);
        // Generalized channel adaptation N<->M using declared port channel counts
        const uint32_t srcDeclared = (outPortChannels_.count(u.fromIndex) && outPortChannels_[u.fromIndex].count(u.fromPort))
                                      ? outPortChannels_[u.fromIndex][u.fromPort] : 0u;
        const uint32_t dstDeclared = (inPortChannels_.count(ni) && inPortChannels_[ni].count(u.toPort))
                                      ? inPortChannels_[ni][u.toPort] : 0u;
        adaptAndAccumulate(src.data(), buf, static_cast<uint32_t>(ctx.frames), channels, srcDeclared, dstDeclared, g);
      }
    }
    // Default mixing policy: only use port 0 as the node's main input.
    // Additional ports (e.g., sidechain) are not mixed into the main input and are provided
    // to port-aware nodes via portSums (e.g., CompressorNode reads port 1 separately).
    if (!portSums.empty()) {
      auto it0 = portSums.find(0u);
      if (it0 != portSums.end()) work_ = it0->second; else std::fill(work_.begin(), work_.end(), 0.0f);
    }
    Node* node = nodes_[ni].node.get();
    if (auto* d = dynamic_cast<DelayNode*>(node)) {
      // process effect in-place over summed input
      // copy work_ into node out buffer, then process in place
      auto& out = outBuffers_[ni];
      std::copy(work_.begin(), work_.end(), out.begin());
      d->processInPlace(ctx, out.data(), channels);
      if (statsEnabled_) accumulateStats(ni, out.data(), ctx.frames, channels);
    } else if (auto* c = dynamic_cast<CompressorNode*>(node)) {
      // If sidechain is provided on port 1, use it; else self-detect
      auto& out = outBuffers_[ni];
      std::copy(work_.begin(), work_.end(), out.begin());
      scWork_.assign(total, 0.0f);
      auto itSC = portSums.find(1u);
      if (itSC != portSums.end()) scWork_ = itSC->second;
      c->applySidechain(ctx, out.data(), scWork_.data(), channels);
      if (statsEnabled_) accumulateStats(ni, out.data(), ctx.frames, channels);
    } else if (auto* m = dynamic_cast<MeterNode*>(node)) {
      // pass-through input to output
      auto& out = outBuffers_[ni];
      std::copy(work_.begin(), work_.end(), out.begin());
      m->updateFromBuffer(out.data(), ctx.frames, channels);
      if (statsEnabled_) accumulateStats(ni, out.data(), ctx.frames, channels);
    } else {
      // generator/process node writes its own output (ignores inputs)
      node->process(ctx, outBuffers_[ni].data(), channels);
      if (statsEnabled_) accumulateStats(ni, outBuffers_[ni].data(), ctx.frames, channels);
    }
    if (cpuStatsEnabled_ || traceEnabled_) {
      const auto tNodeEnd = std::chrono::steady_clock::now();
      const double ns = static_cast<double>(std::chrono::duration_cast<std::chrono::nanoseconds>(tNodeEnd - tNodeStart).count());
      if (ni >= nodeNsSum_.size()) {
        nodeNsSum_.resize(ni + 1, 0.0L);
        nodeNsMax_.resize(ni + 1, 0.0);
        nodeCalls_.resize(ni + 1, 0u);
      }
      if (cpuStatsEnabled_) {
        nodeNsSum_[ni] += static_cast<long double>(ns);
        if (ns > nodeNsMax_[ni]) nodeNsMax_[ni] = ns;
        nodeCalls_[ni] += 1u;
      }
      if (traceEnabled_) {
        const double ts_us = static_cast<double>(
          std::chrono::duration_cast<std::chrono::microseconds>(tNodeStart - traceEpoch_).count());
        const double dur_us = ns / 1000.0;
        trace_.push_back(TraceEvt{nodes_[ni].id, ts_us, dur_us});
      }
    }
  }

  // Mix sinks to interleavedOut
  for (size_t i = 0; i < total; ++i) interleavedOut[i] = 0.0f;
  // Apply dry sends from connections
  if (!connections_.empty()) {
    std::unordered_map<std::string,size_t> idToIdx;
    idToIdx.reserve(nodes_.size());
    for (size_t i = 0; i < nodes_.size(); ++i) idToIdx.emplace(nodes_[i].id, i);
    for (const auto& e : connections_) {
      auto itF = idToIdx.find(e.from);
      if (itF == idToIdx.end()) continue;
      // Prevent double-count: if a source is explicitly mixed via mixer inputs,
      // suppress its dry sends to the final mix.
      if (!mixerInputIds_.empty()) {
        const std::string& fromId = nodes_[itF->second].id;
        if (mixerInputIds_.count(fromId)) continue;
      }
      const float dry = e.dryPercent * (1.0f/100.0f);
      if (dry <= 0.0f) continue;
      const auto& src = outBuffers_[itF->second];
      for (size_t i = 0; i < total; ++i) interleavedOut[i] += src[i] * dry;
    }
  }
  for (size_t idx = 0; idx < nodes_.size(); ++idx) {
    const bool isSink = (downstream_.find(idx) == downstream_.end());
    float gain = 0.0f;
    if (mixer_) {
      for (const auto& ch : mixer_->channels()) if (ch.id == nodes_[idx].id) { gain = ch.gain; break; }
    }
    if (gain == 0.0f && isSink) gain = 1.0f;
    if (gain == 0.0f) continue;
    const auto& src = outBuffers_[idx];
    for (size_t i = 0; i < total; ++i) interleavedOut[i] += src[i] * gain;
  }
  if (mixer_) mixer_->process(ctx, interleavedOut, channels);
  if (cpuStatsEnabled_) {
    const auto tBlockEnd = std::chrono::steady_clock::now();
    const double ns = static_cast<double>(std::chrono::duration_cast<std::chrono::nanoseconds>(tBlockEnd - tBlockStart).count());
    const double budgetNs = (ctx.sampleRate > 0.0)
      ? (1e9 * static_cast<double>(ctx.frames) / ctx.sampleRate)
      : 0.0;
    const double pct = (budgetNs > 0.0) ? (ns / budgetNs * 100.0) : 0.0;
    cpuNsSum_ += static_cast<long double>(ns);
    cpuPctSum_ += pct;
    cpuBlocks_ += 1u;
    if (ns > cpuNsMax_) cpuNsMax_ = ns;
    if (pct > cpuPctMax_) cpuPctMax_ = pct;
    if (budgetNs > 0.0 && ns > budgetNs) cpuOverruns_ += 1u;
  }
}

void Graph::initStats() {
  nodeAccums_.assign(nodes_.size(), NodeAccum{});
}

void Graph::accumulateStats(size_t nodeIdx, const float* interleaved, uint32_t frames, uint32_t channels) {
  if (nodeIdx >= nodeAccums_.size()) return;
  auto& a = nodeAccums_[nodeIdx];
  const size_t n = static_cast<size_t>(frames) * channels;
  for (size_t i = 0; i < n; ++i) {
    const double s = interleaved[i];
    const double aabs = std::fabs(s);
    if (aabs > a.peak) a.peak = aabs;
    a.sumSq += static_cast<long double>(s) * static_cast<long double>(s);
  }
  a.count += static_cast<uint64_t>(n);
}

void Graph::enableStats(bool on) { statsEnabled_ = on; if (on) initStats(); }

void Graph::enableCpuStats(bool on) {
  cpuStatsEnabled_ = on;
  if (on) {
    cpuNsSum_ = 0.0L; cpuNsMax_ = 0.0; cpuPctSum_ = 0.0; cpuPctMax_ = 0.0; cpuBlocks_ = 0; cpuOverruns_ = 0;
    nodeNsSum_.assign(nodes_.size(), 0.0L); nodeNsMax_.assign(nodes_.size(), 0.0); nodeCalls_.assign(nodes_.size(), 0u);
  }
}

void Graph::enableTrace(const char* path) {
  if (path && *path) { preparedValid_ = false; traceEnabled_ = true; tracePath_ = path; trace_.clear(); traceEpoch_ = std::chrono::steady_clock::time_point{}; }
}

void Graph::flushTrace() {
  if (!traceEnabled_ || tracePath_.empty()) return;
  FILE* f = std::fopen(tracePath_.c_str(), "wb");
  if (!f) return;
  std::fprintf(f, "{\n  \"traceEvents\": [\n");
  for (size_t i = 0; i < trace_.size(); ++i) {
    const auto& e = trace_[i];
    std::fprintf(f,
      "    {\"name\":\"%s\",\"ph\":\"X\",\"ts\":%.3f,\"dur\":%.3f,\"pid\":1,\"tid\":1}%s\n",
      e.name.c_str(), e.ts_us, e.dur_us, (i + 1 < trace_.size()) ? "," : "");
  }
  std::fprintf(f, "  ]\n}\n");
  std::fclose(f);
}

std::vector<Graph::NodeMeter> Graph::getNodeMeters(uint32_t /*channels*/) const {
  std::vector<NodeMeter> out;
  out.reserve(nodes_.size());
  for (size_t i = 0; i < nodes_.size(); ++i) {
    const auto& a = nodeAccums_.empty() ? NodeAccum{} : nodeAccums_[i];
    double peakDb = (a.peak > 0.0) ? 20.0 * std::log10(a.peak) : -INFINITY;
    double rmsDb = -INFINITY;
    if (a.count > 0) {
      const double rms = std::sqrt(static_cast<double>(a.sumSq / static_cast<long double>(a.count)));
      rmsDb = (rms > 0.0) ? 20.0 * std::log10(rms) : -INFINITY;
    }
    out.push_back(NodeMeter{nodes_[i].id, peakDb, rmsDb});
  }
  return out;
}

Graph::CpuSummary Graph::getCpuSummary() const {
  const double avgNs = (cpuBlocks_ > 0) ? static_cast<double>(cpuNsSum_ / static_cast<long double>(cpuBlocks_)) : 0.0;
  const double avgPct = (cpuBlocks_ > 0) ? (cpuPctSum_ / static_cast<double>(cpuBlocks_)) : 0.0;
  return CpuSummary{ avgNs / 1e6, cpuNsMax_ / 1e6, avgPct, cpuPctMax_, cpuBlocks_, cpuOverruns_ };
}

std::vector<Graph::NodeCpu> Graph::getPerNodeCpu() const {
  std::vector<NodeCpu> v; v.reserve(nodes_.size());
  for (size_t i = 0; i < nodes_.size(); ++i) {
    const double avgNs = (nodeCalls_.size() > i && nodeCalls_[i] > 0)
      ? static_cast<double>(nodeNsSum_[i] / static_cast<long double>(nodeCalls_[i])) : 0.0;
    const double maxNs = (nodeNsMax_.size() > i) ? nodeNsMax_[i] : 0.0;
    v.push_back(NodeCpu{nodes_[i].id, avgNs / 1e3, maxNs / 1e3});
  }
  return v;
}

void Graph::rebuildTopology() {
  preparedValid_ = false;
  insertionOrder_.clear(); insertionOrder_.reserve(nodes_.size());
  for (size_t i = 0; i < nodes_.size(); ++i) insertionOrder_.push_back(i);
  // Map id->index
  std::unordered_map<std::string,size_t> idToIdx;
  for (size_t i = 0; i < nodes_.size(); ++i) idToIdx[nodes_[i].id] = i;
  upstream_.clear(); downstream_.clear();
  std::vector<int> indeg(nodes_.size(), 0);
  for (const auto& e : connections_) {
    auto itF = idToIdx.find(e.from), itT = idToIdx.find(e.to);
    if (itF == idToIdx.end() || itT == idToIdx.end()) continue;
    const float g = e.gainPercent * (1.0f/100.0f);
    upstream_[itT->second].push_back(UpEdge{itF->second, g, e.fromPort, e.toPort});
    downstream_[itF->second].push_back(itT->second);
    indeg[itT->second]++;
  }
  // Kahn topo
  topoOrder_.clear(); topoOrder_.reserve(nodes_.size());
  std::vector<size_t> q; q.reserve(nodes_.size());
  for (size_t i=0;i<nodes_.size();++i) if (indeg[i]==0) q.push_back(i);
  for (size_t qi=0; qi<q.size(); ++qi) {
    auto u = q[qi]; topoOrder_.push_back(u);
    auto it = downstream_.find(u);
    if (it != downstream_.end()) {
      for (auto v : it->second) { if (--indeg[v]==0) q.push_back(v); }
    }
  }
  if (topoOrder_.size() != nodes_.size()) {
    // cycle or disconnected nodes; keep insertion order as fallback
    topoOrder_.clear();
  }
  topoDirty_ = false;
}

void Graph::adaptAndAccumulate(const float* src, std::vector<float>& dst,
                        uint32_t frames, uint32_t graphCh,
                        uint32_t srcDeclared, uint32_t dstDeclared,
                        float gain) {
  const size_t total = static_cast<size_t>(frames) * static_cast<size_t>(graphCh);
  const uint32_t srcCh = (srcDeclared == 0u) ? graphCh : srcDeclared;
  const uint32_t dstCh = (dstDeclared == 0u) ? graphCh : dstDeclared;

  // If either side is mono, average to mono and duplicate across graph channels
  if (srcCh == 1u || dstCh == 1u) {
    for (uint32_t f = 0; f < frames; ++f) {
      // Average across graph channels (robust even if actual src duplicated)
      double sum = 0.0;
      for (uint32_t c = 0; c < graphCh; ++c) sum += static_cast<double>(src[static_cast<size_t>(f)*graphCh + c]);
      const float m = static_cast<float>(sum / static_cast<double>(graphCh));
      for (uint32_t c = 0; c < graphCh; ++c) dst[static_cast<size_t>(f)*graphCh + c] += m * gain;
    }
    return;
  }

  // Otherwise, pass-through channel-wise (graph channels act as max width).
  // If declared counts differ but both >1, use modulo mapping as a simple adapter.
  if (srcCh == dstCh) {
    for (size_t i = 0; i < total; ++i) dst[i] += src[i] * gain;
    return;
  }
  for (uint32_t f = 0; f < frames; ++f) {
    for (uint32_t c = 0; c < graphCh; ++c) {
      const uint32_t s = (c % graphCh); // graph-sized interleaved
      dst[static_cast<size_t>(f)*graphCh + c] += src[static_cast<size_t>(f)*graphCh + s] * gain;
    }
  }
}

// Routing and summation order intentionally match Graph::process. This opt-in
// path does not promise that arbitrary Node implementations are allocation-free.

void Graph::prepareRealtime(double sampleRate, uint32_t maxFrames, uint32_t channels) {
  preparedValid_ = false;
  if (!std::isfinite(sampleRate) || sampleRate <= 0.0 || maxFrames == 0)
    throw std::invalid_argument("Prepared graph requires a positive finite rate and frame capacity");
  if (channels != 1 && channels != 2)
    throw std::invalid_argument("Prepared graph currently supports mono or stereo");
  if (traceEnabled_)
    throw std::invalid_argument("Prepared graph does not support allocating performance traces");

  PreparedGraphState plan;
  plan.sampleRate = sampleRate;
  plan.maxFrames = maxFrames;
  plan.channels = channels;
  const size_t capacity = static_cast<size_t>(maxFrames) * channels;
  plan.silence.assign(capacity, 0.0f);
  plan.nodes.resize(nodes_.size());
  plan.targets.reserve(nodes_.size());
  for (size_t i = 0; i < nodes_.size(); ++i) {
    if (!nodes_[i].node || nodes_[i].id.empty() || !plan.targets.emplace(nodes_[i].id, i).second)
      throw std::invalid_argument("Prepared graph requires unique nonempty IDs and valid nodes");
  }
  for (const auto& edge : connections_) {
    if (!plan.targets.contains(edge.from) || !plan.targets.contains(edge.to))
      throw std::invalid_argument("Prepared graph connection references an unknown node");
    if (!std::isfinite(edge.gainPercent) || !std::isfinite(edge.dryPercent))
      throw std::invalid_argument("Prepared graph connection gains must be finite");
  }
  if (mixer_) {
    if (!std::isfinite(mixer_->masterGain()))
      throw std::invalid_argument("Prepared graph mixer gain must be finite");
    for (const auto& channel : mixer_->channels()) {
      if (!plan.targets.contains(channel.id) || !std::isfinite(channel.gain))
        throw std::invalid_argument("Prepared graph mixer input is unknown or nonfinite");
    }
  }

  rebuildTopology();
  if (topoOrder_.size() != nodes_.size())
    throw std::invalid_argument("Prepared graph does not support cyclic connections");
  plan.order = topoOrder_;
  for (size_t index = 0; index < nodes_.size(); ++index) {
    auto& item = plan.nodes[index];
    item.node = nodes_[index].node.get();
    item.delay = dynamic_cast<DelayNode*>(item.node);
    item.compressor = dynamic_cast<CompressorNode*>(item.node);
    item.meter = dynamic_cast<MeterNode*>(item.node);
    item.output.assign(capacity, 0.0f);
    std::unordered_map<uint32_t, size_t> portIndexes;
    const auto upstream = upstream_.find(index);
    if (upstream != upstream_.end()) {
      item.routes.reserve(upstream->second.size());
      for (const auto& edge : upstream->second) {
        const auto [port, inserted] = portIndexes.emplace(edge.toPort, item.ports.size());
        if (inserted) item.ports.emplace_back(capacity, 0.0f);
        if (edge.toPort == 0) item.mainPort = port->second;
        if (edge.toPort == 1) item.sidechainPort = port->second;
        item.routes.push_back({edge.fromIndex, port->second,
            getDeclaredOutChannels(edge.fromIndex, edge.fromPort),
            getDeclaredInChannels(index, edge.toPort), edge.gain});
      }
    }
    // Keep the legacy sink fallback, including its behavior for an explicit
    // zero mixer input, until a separately reviewed mixing-policy change.
    item.mixGain = mixerGainForId(nodes_[index].id);
    if (item.mixGain == 0.0f && !downstream_.contains(index)) item.mixGain = 1.0f;
  }
  for (const auto& edge : connections_) {
    const auto index = plan.targets.at(edge.from);
    if (mixerInputIds_.contains(nodes_[index].id)) continue;
    const float gain = edge.dryPercent * (1.0f / 100.0f);
    if (gain > 0.0f) plan.drySends.push_back({index, gain});
  }

  // Node allocation/preparation occurs before the plan becomes processable.
  for (auto& item : plan.nodes) {
    if (item.delay) item.delay->prepareRealtime(sampleRate, maxFrames, channels);
    else if (auto* spectral = dynamic_cast<SpectralDuckerNode*>(item.node))
      spectral->prepareRealtime(sampleRate, maxFrames, channels);
    else item.node->prepare(sampleRate, maxFrames);
  }
  if (statsEnabled_) initStats();
  if (cpuStatsEnabled_) {
    nodeNsSum_.assign(nodes_.size(), 0.0L);
    nodeNsMax_.assign(nodes_.size(), 0.0);
    nodeCalls_.assign(nodes_.size(), 0u);
  }
  prepared_ = std::move(plan);
  preparedValid_ = true;
}

Graph::PreparedProcessStatus Graph::processPrepared(
    ProcessContext ctx, std::span<float> output, uint32_t channels) noexcept {
  const auto fail = [&](PreparedProcessStatus result) {
    std::fill(output.begin(), output.end(), 0.0f);
    return result;
  };
  if (!preparedValid_) return fail(PreparedProcessStatus::NotPrepared);
  if (channels != prepared_.channels) return fail(PreparedProcessStatus::InvalidLayout);
  if (ctx.frames > prepared_.maxFrames) return fail(PreparedProcessStatus::CapacityExceeded);
  if (ctx.sampleRate != prepared_.sampleRate || !std::isfinite(ctx.sampleRate) ||
      output.size() < static_cast<size_t>(ctx.frames) * channels)
    return fail(PreparedProcessStatus::InvalidContext);
  try {
    processPreparedValid(ctx, output.data(), channels);
    return PreparedProcessStatus::Ok;
  } catch (...) {
    // Processing state may be partially advanced; explicit preparation is
    // required before retrying after a node failure.
    preparedValid_ = false;
    return fail(PreparedProcessStatus::NodeFailure);
  }
}

bool Graph::handlePreparedEvent(const Command& command) noexcept {
  if (!preparedValid_ || !command.nodeId) return false;
  const auto found = prepared_.targets.find(command.nodeId);
  if (found == prepared_.targets.end()) return false;
  try {
    prepared_.nodes[found->second].node->handleEvent(command);
    return true;
  } catch (...) {
    preparedValid_ = false;
    return false;
  }
}

void Graph::processPreparedValid(ProcessContext ctx, float* output, uint32_t channels) {
  const size_t total = static_cast<size_t>(ctx.frames) * channels;
  if (total == 0) return;
  const auto blockStart = cpuStatsEnabled_ ? std::chrono::steady_clock::now()
                                         : std::chrono::steady_clock::time_point{};
  for (auto& item : prepared_.nodes) {
    std::fill_n(item.output.begin(), total, 0.0f);
    for (auto& port : item.ports) std::fill_n(port.begin(), total, 0.0f);
  }
  for (const size_t index : prepared_.order) {
    auto& item = prepared_.nodes[index];
    const auto nodeStart = cpuStatsEnabled_ ? std::chrono::steady_clock::now()
                                          : std::chrono::steady_clock::time_point{};
    for (const auto& route : item.routes) {
      adaptAndAccumulate(prepared_.nodes[route.fromIndex].output.data(),
          item.ports[route.portIndex], ctx.frames, channels,
          route.sourceChannels, route.destinationChannels, route.gain);
    }
    if (item.delay || item.compressor || item.meter) {
      if (item.mainPort != std::numeric_limits<size_t>::max())
        std::copy_n(item.ports[item.mainPort].begin(), total, item.output.begin());
      if (item.delay) {
        item.delay->processInPlace(ctx, item.output.data(), channels);
      } else if (item.compressor) {
        const float* sidechain = item.sidechainPort == std::numeric_limits<size_t>::max()
            ? prepared_.silence.data() : item.ports[item.sidechainPort].data();
        item.compressor->applySidechain(ctx, item.output.data(), sidechain, channels);
      } else {
        item.meter->updateFromBuffer(item.output.data(), ctx.frames, channels);
      }
    } else {
      item.node->process(ctx, item.output.data(), channels);
    }
    if (statsEnabled_) accumulateStats(index, item.output.data(), ctx.frames, channels);
    if (cpuStatsEnabled_) {
      const double ns = static_cast<double>(std::chrono::duration_cast<std::chrono::nanoseconds>(
          std::chrono::steady_clock::now() - nodeStart).count());
      nodeNsSum_[index] += static_cast<long double>(ns);
      nodeNsMax_[index] = std::max(nodeNsMax_[index], ns);
      ++nodeCalls_[index];
    }
  }
  std::fill_n(output, total, 0.0f);
  for (const auto& send : prepared_.drySends) {
    const auto& source = prepared_.nodes[send.fromIndex].output;
    for (size_t i = 0; i < total; ++i) output[i] += source[i] * send.gain;
  }
  for (const auto& item : prepared_.nodes) {
    if (item.mixGain == 0.0f) continue;
    for (size_t i = 0; i < total; ++i) output[i] += item.output[i] * item.mixGain;
  }
  if (mixer_) mixer_->process(ctx, output, channels);
  if (cpuStatsEnabled_) {
    const double ns = static_cast<double>(std::chrono::duration_cast<std::chrono::nanoseconds>(
        std::chrono::steady_clock::now() - blockStart).count());
    const double budget = 1e9 * static_cast<double>(ctx.frames) / ctx.sampleRate;
    const double percentage = ns / budget * 100.0;
    cpuNsSum_ += static_cast<long double>(ns);
    cpuPctSum_ += percentage;
    ++cpuBlocks_;
    cpuNsMax_ = std::max(cpuNsMax_, ns);
    cpuPctMax_ = std::max(cpuPctMax_, percentage);
    if (ns > budget) ++cpuOverruns_;
  }
}
