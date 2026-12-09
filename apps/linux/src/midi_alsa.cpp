#include "midi_alsa.hpp"

#include <alsa/asoundlib.h>
#include <poll.h>

#include <algorithm>

AlsaMidi::AlsaMidi(Messages messages, Devices devices) : onMessages_(std::move(messages)), onDevices_(std::move(devices)) {}

AlsaMidi::~AlsaMidi() { stop(); }

bool AlsaMidi::start() {
    std::lock_guard<std::mutex> g(m_);
    if (seq_) return true;
    if (snd_seq_open(&seq_, "default", SND_SEQ_OPEN_DUPLEX, SND_SEQ_NONBLOCK) < 0) {
        seq_ = nullptr;
        return false;
    }
    snd_seq_set_client_name(seq_, "Firefin DJ Deck");
    self_ = snd_seq_client_id(seq_);
    inPort_ = snd_seq_create_simple_port(seq_, "DJ Deck in", SND_SEQ_PORT_CAP_WRITE | SND_SEQ_PORT_CAP_SUBS_WRITE,
                                         SND_SEQ_PORT_TYPE_MIDI_GENERIC | SND_SEQ_PORT_TYPE_APPLICATION);
    outPort_ = snd_seq_create_simple_port(seq_, "DJ Deck out", SND_SEQ_PORT_CAP_READ | SND_SEQ_PORT_CAP_SUBS_READ,
                                          SND_SEQ_PORT_TYPE_MIDI_GENERIC | SND_SEQ_PORT_TYPE_APPLICATION);
    if (inPort_ < 0 || outPort_ < 0) {
        snd_seq_close(seq_);
        seq_ = nullptr;
        return false;
    }
    // Told when devices come and go.
    snd_seq_connect_from(seq_, inPort_, SND_SEQ_CLIENT_SYSTEM, SND_SEQ_PORT_SYSTEM_ANNOUNCE);
    rescan();
    running_ = true;
    thread_ = std::thread([this] { run(); });
    return true;
}

void AlsaMidi::stop() {
    running_ = false;
    if (thread_.joinable()) thread_.join();
    std::lock_guard<std::mutex> g(m_);
    if (seq_) snd_seq_close(seq_);
    seq_ = nullptr;
    from_.clear();
    to_.clear();
    names_.clear();
}

void AlsaMidi::rescan() {
    std::set<std::pair<int, int>> from, to;
    std::vector<std::string> names;
    snd_seq_client_info_t* client;
    snd_seq_port_info_t* port;
    snd_seq_client_info_alloca(&client);
    snd_seq_port_info_alloca(&port);
    snd_seq_client_info_set_client(client, -1);
    while (snd_seq_query_next_client(seq_, client) >= 0) {
        const int c = snd_seq_client_info_get_client(client);
        const std::string name = snd_seq_client_info_get_name(client);
        // Not the system, not this, not the loopback ("Midi Through").
        if (c == SND_SEQ_CLIENT_SYSTEM || c == self_ || name.find("Midi Through") != std::string::npos) continue;
        snd_seq_port_info_set_client(port, c);
        snd_seq_port_info_set_port(port, -1);
        bool sends = false;
        while (snd_seq_query_next_port(seq_, port) >= 0) {
            const unsigned caps = snd_seq_port_info_get_capability(port);
            const unsigned type = snd_seq_port_info_get_type(port);
            if (!(type & (SND_SEQ_PORT_TYPE_MIDI_GENERIC | SND_SEQ_PORT_TYPE_HARDWARE | SND_SEQ_PORT_TYPE_PORT))) continue;
            const std::pair<int, int> at{c, snd_seq_port_info_get_port(port)};
            if ((caps & SND_SEQ_PORT_CAP_READ) && (caps & SND_SEQ_PORT_CAP_SUBS_READ)) {
                from.insert(at);
                sends = true;
            }
            if ((caps & SND_SEQ_PORT_CAP_WRITE) && (caps & SND_SEQ_PORT_CAP_SUBS_WRITE)) to.insert(at);
        }
        if (sends) names.push_back(name);
    }
    for (const auto& p : from)
        if (!from_.count(p)) snd_seq_connect_from(seq_, inPort_, p.first, p.second);
    for (const auto& p : to)
        if (!to_.count(p)) snd_seq_connect_to(seq_, outPort_, p.first, p.second);
    from_ = std::move(from);
    to_ = std::move(to);
    if (names != names_) {
        names_ = names;
        if (onDevices_) {
            // Told outside the lock: the core may send lights back straight away.
            auto copy = names_;
            m_.unlock();
            onDevices_(copy);
            m_.lock();
        }
    }
}

void AlsaMidi::run() {
    std::vector<pollfd> fds;
    {
        std::lock_guard<std::mutex> g(m_);
        const int n = snd_seq_poll_descriptors_count(seq_, POLLIN);
        fds.resize(static_cast<size_t>(std::max(n, 0)));
        snd_seq_poll_descriptors(seq_, fds.data(), static_cast<unsigned>(fds.size()), POLLIN);
    }
    while (running_) {
        if (::poll(fds.data(), fds.size(), 200) <= 0) continue;
        std::vector<std::array<int, 3>> got;
        bool changed = false;
        {
            std::lock_guard<std::mutex> g(m_);
            if (!seq_) break;
            snd_seq_event_t* ev = nullptr;
            while (snd_seq_event_input(seq_, &ev) >= 0 && ev) {
                const int ch = ev->data.note.channel & 0x0F;
                switch (ev->type) {
                case SND_SEQ_EVENT_NOTEON:
                    got.push_back({0x90 | ch, ev->data.note.note & 0x7F, ev->data.note.velocity & 0x7F});
                    break;
                case SND_SEQ_EVENT_NOTEOFF:
                    got.push_back({0x80 | ch, ev->data.note.note & 0x7F, ev->data.note.velocity & 0x7F});
                    break;
                case SND_SEQ_EVENT_CONTROLLER:
                    got.push_back({0xB0 | (ev->data.control.channel & 0x0F), static_cast<int>(ev->data.control.param & 0x7F),
                                   ev->data.control.value & 0x7F});
                    break;
                case SND_SEQ_EVENT_CONTROL14: {
                    // A 14-bit fader merged by the sequencer: as the controller sent it, coarse then fine.
                    const int c = ev->data.control.channel & 0x0F, num = static_cast<int>(ev->data.control.param & 0x1F);
                    const int v = ev->data.control.value & 0x3FFF;
                    got.push_back({0xB0 | c, num, v >> 7});
                    got.push_back({0xB0 | c, num + 0x20, v & 0x7F});
                    break;
                }
                case SND_SEQ_EVENT_CLIENT_START:
                case SND_SEQ_EVENT_CLIENT_EXIT:
                case SND_SEQ_EVENT_PORT_START:
                case SND_SEQ_EVENT_PORT_EXIT:
                    changed = true;
                    break;
                default:
                    break;
                }
            }
            if (changed) rescan();
        }
        if (!got.empty() && onMessages_) onMessages_(got);
    }
}

void AlsaMidi::send(const std::vector<std::array<int, 3>>& messages) {
    std::lock_guard<std::mutex> g(m_);
    if (!seq_) return;
    for (const auto& msg : messages) {
        snd_seq_event_t ev;
        snd_seq_ev_clear(&ev);
        snd_seq_ev_set_source(&ev, outPort_);
        snd_seq_ev_set_subs(&ev);
        snd_seq_ev_set_direct(&ev);
        const int type = msg[0] & 0xF0, ch = msg[0] & 0x0F;
        if (type == 0x90)
            snd_seq_ev_set_noteon(&ev, ch, msg[1] & 0x7F, msg[2] & 0x7F);
        else if (type == 0x80)
            snd_seq_ev_set_noteoff(&ev, ch, msg[1] & 0x7F, msg[2] & 0x7F);
        else if (type == 0xB0)
            snd_seq_ev_set_controller(&ev, ch, msg[1] & 0x7F, msg[2] & 0x7F);
        else
            continue;
        snd_seq_event_output_direct(seq_, &ev);
    }
}
