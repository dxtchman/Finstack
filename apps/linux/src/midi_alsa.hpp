// DJ controllers on Linux: every MIDI device the ALSA sequencer knows (USB controllers such as Pioneer's DDJ series
// show up without drivers), read on a thread of its own. Notes and control changes go to the core as they come
// (dj.deck.midi), the devices' names when they change (dj.deck.midi.devices), and the core's lights go back out.
// Plain C++ (no Qt), so it can be checked on its own.
#pragma once

#include <array>
#include <atomic>
#include <functional>
#include <mutex>
#include <set>
#include <string>
#include <thread>
#include <utility>
#include <vector>

struct _snd_seq;

class AlsaMidi {
public:
    using Messages = std::function<void(const std::vector<std::array<int, 3>>&)>;
    using Devices = std::function<void(const std::vector<std::string>&)>;

    AlsaMidi(Messages messages, Devices devices);
    ~AlsaMidi();
    AlsaMidi(const AlsaMidi&) = delete;
    AlsaMidi& operator=(const AlsaMidi&) = delete;

    /** Opens the sequencer and starts listening; false when there's no sequencer (no sound system, a container). */
    bool start();
    void stop();
    /** Messages for the controllers (their lights): [status, data1, data2] each. */
    void send(const std::vector<std::array<int, 3>>& messages);

private:
    void run();
    void rescan();  // the lock held

    Messages onMessages_;
    Devices onDevices_;
    std::mutex m_;
    _snd_seq* seq_ = nullptr;
    int self_ = -1;
    int inPort_ = -1;
    int outPort_ = -1;
    std::set<std::pair<int, int>> from_;  // ports read from
    std::set<std::pair<int, int>> to_;    // ports written to (lights)
    std::vector<std::string> names_;
    std::atomic<bool> running_{false};
    std::thread thread_;
};
