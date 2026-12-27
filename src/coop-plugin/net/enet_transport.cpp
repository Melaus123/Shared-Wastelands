// enet_transport.cpp - ITransport over ENet (direct IP / LAN backend).
//
// One of TWO equal backends (user amendment: the player picks; no default). Ships first
// only because it is testable on a single machine via loopback with the two-instance
// harness (F018).
//
// Wire format: a 5-byte header then payload.
//   [0]     msg type (u8)
//   [1..4]  payload length (u32, little-endian - both peers are x64 Windows, and the
//           version handshake refuses mismatched builds, so no byte-order dance)
// ENet already frames packets, so the length is a redundancy check that catches a
// truncated/foreign packet before it reaches the replication layer.

#include "transport.h"

#include "../coop_log.h"

#define ENET_IMPLEMENTATION_NOT_USED  // (ENet has no header-only mode; sources are compiled separately)
#include "../third_party/enet/include/enet/enet.h"
#include "../../common/sendbound.h"   /* M16 (T-197): what waits to be sent on this link is bounded */
// PROBE-START: P199 - the live-wait stamps
#include "../../common/p199livewait.h"
// PROBE-END: P199
#include "../../common/typetally.h"   /* what each link carried, by message type - the [NET] TRAFFIC REPORT line */
#include "../config.h"   /* ConfigBenchCapKbs (TEST ONLY) */
#include "../../common/sendbundle.h"   /* M13: what is handed to ENet for the world server during one pass leaves as one packet per lane */
#include "steam_transport.h"   /* the factory's Steam backend */
#include "../store.h"   /* T-1118 (a) review fold: StoreMainThreadId - only the main thread's waits for the link's lock are timed */
#include "../../common/netthrottle.h"   /* T-1168 TEST-ONLY netthrottle off|on: ENet's throttle terms and the log line */
namespace coop { long MainFrameCount(); }   /* T-1547 review fold 1: spawn.cpp - the main thread's frame count, read by the link helper */

#include <sstream>
#include <locale>
#include <cstring>

namespace coop {
namespace net {

namespace {

const unsigned char kHeaderBytes = 5;
typedef char M13FrameHeaderAgrees[((size_t)kHeaderBytes == coopbundle::kFrameHeader) ? 1 : -1];
/* M13: sendbundle.h's size budget is ENet's own fragment threshold - its copies of ENet's wire sizes must be these. */
typedef char M13EnetSizesAgree[(sizeof(ENetProtocolHeader) == coopbundle::kEnetProtocolHeader && sizeof(ENetProtocolSendFragment) == coopbundle::kEnetSendFragment
    && sizeof(ENetProtocolSendReliable) == coopbundle::kEnetSendReliable && sizeof(ENetProtocolSendUnsequenced) == coopbundle::kEnetSendUnsequenced
    && sizeof(ENetProtocolAcknowledge) == coopbundle::kEnetAcknowledge && (unsigned int)ENET_PROTOCOL_MINIMUM_MTU == coopbundle::kEnetMinimumMtu
    && (unsigned int)ENET_PROTOCOL_MAXIMUM_MTU == coopbundle::kEnetMaximumMtu) ? 1 : -1];

/* M16 (T-197): THIS LINK'S NETWORK QUEUE, counted by ENet's own packet free callback - a packet is freed when it is
   on the wire (unreliable) or acknowledged (reliable), so count/bytes are what ENet still holds for this link; freed counts
   every packet ENet let go (KeepServiced's ackedPackets is its rise during the helper's passes). */
// PROBE-START: P199 - the link's live-wait stamps, closed or lost here when ENet frees a packet (p199 0 = none), and the link's peer (P199b: is it still up?); the original line, plus p199 / p199Peer
struct SbNetQ { long long count, bytes, freed, freedBytes, freedSure; p199::Link* p199; ENetPeer** p199Peer; SbNetQ() : count(0), bytes(0), freed(0), freedBytes(0), freedSure(0), p199(0), p199Peer(0) {} };   /* T-1118 (b): freedBytes = every byte ENet let go - the drain rate (livefirst::Rate); freedSure = the guaranteed ones of them (acknowledged) */
// PROBE-END: P199
void SbOnPacketFree(ENetPacket* p)
{
    SbNetQ* q = (SbNetQ*)p->userData;
    if (q != 0) { --q->count; q->bytes -= (long long)p->dataLength; ++q->freed; q->freedBytes += (long long)p->dataLength; if ((p->flags & ENET_PACKET_FLAG_RELIABLE) != 0) q->freedSure += (long long)p->dataLength; }
    // PROBE-START: P199 - a stamped packet freed: on the wire or acknowledged (flag SENT) closes its stamps; one freed unsent
    // P199b: was dropped by ENet's throttle while the peer is up, or went with the link once ENet reset the peer (DISCONNECTED first)
    if (q != 0 && q->p199 != 0)
    {
        const ENetPeer* pe = q->p199Peer != 0 ? *q->p199Peer : 0;
        const bool up = pe != 0 && (pe->state == ENET_PEER_STATE_CONNECTED || pe->state == ENET_PEER_STATE_DISCONNECT_LATER);
        q->p199->Freed(p, (p->flags & ENET_PACKET_FLAG_SENT) != 0, up);
    }
    // PROBE-END: P199
}

std::string N(long long v)   // RE_Kenshi's locale mangles raw numbers (F030)
{
    std::stringstream ss;
    ss.imbue(std::locale::classic());
    ss << v;
    return ss.str();
}

/* T-1168 (owner 1425 a) TEST-ONLY `netthrottle off|on` (src/common/netthrottle.h says which ENet terms and why): every EnetTransport
   alive is listed here, so the switch reaches each of this game's ENet links at once (NetThrottleSet). The list has its own lock, taken
   before a link's lock and never while one is held. Steam links are not ENet and are not touched. */
typedef char NetThrottleAgreesWithEnet[(netthrottle::kScale == (unsigned)ENET_PEER_PACKET_THROTTLE_SCALE && netthrottle::kDefInterval == (unsigned)ENET_PEER_PACKET_THROTTLE_INTERVAL
    && netthrottle::kDefAccel == (unsigned)ENET_PEER_PACKET_THROTTLE_ACCELERATION && netthrottle::kDefDecel == (unsigned)ENET_PEER_PACKET_THROTTLE_DECELERATION) ? 1 : -1];   /* a compile error here = the header and ENet disagree */
class EnetTransport;
struct NtRegistry
{
    CRITICAL_SECTION cs;
    std::vector<EnetTransport*> all;
    NtRegistry() { ::InitializeCriticalSection(&cs); }
};
NtRegistry s_ntReg;            /* made at the plugin's load, before any link */
volatile LONG s_ntOff = 1;     /* 1 while the shipped / off terms are in force (T-1168 (c): from the plugin's load): a link that connects gets them; 0 after `netthrottle on` (TEST-ONLY) */
void NtList(EnetTransport* t, bool add)
{
    ::EnterCriticalSection(&s_ntReg.cs);
    if (add) s_ntReg.all.push_back(t);
    else for (size_t i = 0; i < s_ntReg.all.size(); ++i) if (s_ntReg.all[i] == t) { s_ntReg.all.erase(s_ntReg.all.begin() + i); break; }
    ::LeaveCriticalSection(&s_ntReg.cs);
}
/* one link's ENet terms set for the mode; off also puts the throttle itself back at its limit (it may already have fallen to 0) */
void NtApplyPeer(ENetPeer* p, int mode)
{
    const netthrottle::Terms t = netthrottle::TermsFor(mode);
    enet_peer_throttle_configure(p, t.interval, t.accel, t.decel);
    if (mode == netthrottle::kOff) p->packetThrottle = p->packetThrottleLimit;
}

class EnetTransport : public ITransport
{
public:
    /* T-1118 (a) review fold: WHAT THE HELPER THREAD TOUCHES - the link's lock, its wake event and its two flags - lives in
       this block, apart from the transport. The helper reaches the transport itself (owner) only inside a pass, and it makes
       a pass only while `on` is 1, read under the lock; KeepThreadStop sets `on` to 0 under the lock before it waits for the
       helper to end. So when that wait runs out the transport can still be freed: the block is left allocated, its lock never
       deleted and its event never closed (keepLeaked_), and a helper that wakes later touches only the block. */
    struct KeepShared
    {
        CRITICAL_SECTION cs;
        HANDLE wake;             /* manual reset: set at on, reset at off, set again at stop */
        volatile LONG on, quit;
        EnetTransport* owner;
        linkkeep::FrameWatch watch;   /* T-1547 review fold 1: the main thread's frames in the open window (under cs) */
    };

    /* T-1118 (a): THE LINK'S LOCK (ks_->cs). Every method below that touches ENet, the waiting line or the counters takes it,
       and the helper thread takes it for each pass (KeepServiced). Outside a kept window only the main thread calls in, so
       the lock is always free and taken at once. A wait for it by the main thread is timed into the window's lockWaitMaxUs
       (the [LINK] line's "the main thread waited"); the helper's waits and any other thread's are not timed. A critical
       section is re-entered freely by its owner (Host / Join call Disconnect). */
    void LockIn() const
    {
        if (::TryEnterCriticalSection(&ks_->cs)) return;
        LARGE_INTEGER a; ::QueryPerformanceCounter(&a);
        ::EnterCriticalSection(&ks_->cs);
        const unsigned long mt = coop::StoreMainThreadId();
        if (mt == 0 || ::GetCurrentThreadId() != (DWORD)mt) return;   /* not the main thread (0 = not known yet): not timed */
        LARGE_INTEGER b, f; ::QueryPerformanceCounter(&b); ::QueryPerformanceFrequency(&f);
        if (f.QuadPart <= 0) return;
        const long long us = ((long long)(b.QuadPart - a.QuadPart) * 1000000LL) / (long long)f.QuadPart;
        if (us > keepPass_.lockWaitMaxUs) keepPass_.lockWaitMaxUs = us;
    }
    void LockOut() const { ::LeaveCriticalSection(&ks_->cs); }
    class Guard
    {
    public:
        explicit Guard(const EnetTransport* t) : t_(t) { t_->LockIn(); }
        ~Guard() { t_->LockOut(); }
    private:
        const EnetTransport* t_;
        Guard(const Guard&);
        Guard& operator=(const Guard&);
    };

    EnetTransport()
        : host_(0), peer_(0), state_(LINK_DOWN), sent_(0), recv_(0),
          nextPeerId_(1), hosting_(false), connectGen_(0), tLimit_(0), tMinMs_(0), tMaxMs_(0),
          sbDirect_(0), sbWaited_(0), sbCoalesced_(0), sbEpisodes_(0), sbDropped_(0), sbSendFailed_(0), sbWaitMax_(0), liveDir_(coopsb::kDirNoLive), tallyLink_(nettally::kLinkSession),
          bundle_(false), bnSendFailed_(0), bnRecvBundles_(0), bnRecvBundled_(0), bnRecvBad_(0), bnLinksOn_(0), udpPackets_(0), udpBytes_(0), bytesOut_(0), bytesIn_(0),
          keepThread_(0), ks_(new KeepShared()), keepLeaked_(false),
          lfChunksIn_(0), lfJoinedIn_(0), lfJoinFault_(0), lfJoinDup_(0), lfAheadMaxMs_(0), lfCutLines_(0), lfHandOn_(false), lookupError_(0)
    {
        ::InitializeCriticalSection(&ks_->cs);
        ks_->wake = 0; ks_->on = 0; ks_->quit = 0; ks_->owner = this;
        NtList(this, true);   /* T-1168 TEST-ONLY netthrottle: listed, so the switch reaches this link */
        // PROBE-START: P199 - no stamp handed over yet; ENet's free callback reaches the stamps
        p199Cur_ = -1; p199LastPkt_ = 0; p199Rtt_ = 0; netq_.p199 = &p199_; netq_.p199Peer = &peer_;   /* P199b: the free callback reads whether the peer is up */
        // PROBE-END: P199
    }

    ~EnetTransport()
    {
        NtList(this, false);   /* T-1168: off the netthrottle list first - the switch never reaches a link being taken down */
        KeepThreadStop();   /* T-1118 (a): the helper is gone - or, if it did not end in time, can no longer reach this transport - before the host it services */
        Disconnect();
        if (keepLeaked_) return;   /* the helper may still wait on the block's lock or event: the block stays (KeepThreadStop) */
        ::DeleteCriticalSection(&ks_->cs);
        delete ks_; ks_ = 0;
    }

    /* T-1168 TEST-ONLY netthrottle: this link's ENet terms set for the mode, under the link's lock; 1 = a live link was set, 0 = none */
    int NetThrottleApply(int mode)
    {
        Guard g(this);
        if (host_ == 0 || peer_ == 0 || peer_->state != ENET_PEER_STATE_CONNECTED) return 0;
        NtApplyPeer(peer_, mode);
        return 1;
    }

    bool Host(unsigned short port, std::string* errOut)
    {
        Guard g(this);   /* T-1118 (a): the link's lock */
        if (!EnsureEnet(errOut)) return false;
        Disconnect();

        ENetAddress addr;
        addr.host = ENET_HOST_ANY;
        addr.port = port;

        // 1 peer for the PoC (2-player). Raising this is a constant, not a redesign.
        host_ = enet_host_create(&addr, 1, 2, 0, 0);
        if (host_ == 0)
        {
            if (errOut) *errOut = "enet_host_create failed (port busy?)";
            state_ = LINK_FAILED;
            return false;
        }
        host_->mtu = coopbundle::kLinkMtu;   /* T-1572 (F2427): 1200, not ENet's 1392 - a VPN path that drops larger datagrams stalled the link (sendbundle.h kLinkMtu) */
        BenchCap();
        state_    = LINK_LISTENING;
        hosting_  = true;
        DebugLog("[net] hosting on port " + N(port) + " (direct/ENet)");
        return true;
    }

    int LookupError() const { return lookupError_; }

    bool Join(const std::string& address, unsigned short port, std::string* errOut)
    {
        Guard g(this);   /* T-1118 (a): the link's lock */
        lookupError_ = 0;
        if (!EnsureEnet(errOut)) return false;
        Disconnect();

        host_ = enet_host_create(0, 1, 2, 0, 0);
        if (host_ == 0)
        {
            if (errOut) *errOut = "enet_host_create (client) failed";
            state_ = LINK_FAILED;
            return false;
        }
        host_->mtu = coopbundle::kLinkMtu;   /* T-1572 (F2427): 1200, not ENet's 1392 - a VPN path that drops larger datagrams stalled the link (sendbundle.h kLinkMtu) */
        BenchCap();

        /* The look-up blocks this thread until Windows answers (gethostbyname: a name nobody knows can take seconds). */
        ENetAddress addr;
        ::WSASetLastError(0);
        if (enet_address_set_host(&addr, address.c_str()) != 0)
        {
            const int e = ::WSAGetLastError();
            lookupError_ = (e != 0) ? e : -1;
            if (errOut) *errOut = "cannot resolve address '" + address + "' (Windows error " + N(e) + ")";
            enet_host_destroy(host_); host_ = 0;
            state_ = LINK_FAILED;
            return false;
        }
        addr.port = port;

        peer_ = enet_host_connect(host_, &addr, 2, 0);
        if (peer_ == 0)
        {
            if (errOut) *errOut = "no available peers for connection";
            enet_host_destroy(host_); host_ = 0;
            state_ = LINK_FAILED;
            return false;
        }
        state_   = LINK_CONNECTING;
        hosting_ = false;
        DebugLog("[net] connecting to " + address + ":" + N(port) + " (direct/ENet)");
        return true;
    }

    void Disconnect()
    {
        Guard g(this);   /* T-1118 (a): the link's lock */
        if (peer_ != 0)
        {
            // F069: disconnect_now() DISCARDS the outgoing queue, so a BYE queued just
            // before this never left the machine - a graceful leave was indistinguishable
            // from a crash. Flush what is queued, then disconnect gracefully and give the
            // handshake a brief window; fall back to the abrupt path if it does not land.
            /* mmo5 (T435): NOT enet_peer_disconnect. That queues the DISCONNECT at once, and the far end's
               enet_protocol_handle_disconnect (protocol.c:827) resets ITS queues - throwing away the reliable
               packets it had received but not yet handed to the game (T435: B got neither SESSION_CLOSING nor
               the BYE). disconnect_later sends the DISCONNECT only after every queued reliable command is
               acknowledged (protocol.c:190), so the far end's game has them first. Host and joiner alike. */
            { coopsb::Item x; while (box_.TakeAny(&x)) { if (!SendNow((Channel)x.channel, x.bytes)) ++sbSendFailed_; } }   /* M16: a graceful close hands every waiting message to ENet first */
            SbEdgeLog();   /* M16 (T742): an episode open at the close ends here - its end line is written, not reset silently */
            BundleSealAll();   /* M13: the open bundles go to ENet with everything else before the flush */
            enet_host_flush(host_);
            enet_peer_disconnect_later(peer_, 0);

            ENetEvent ev;
            bool closed = false;
            // ~300 ms total: long enough for a LAN/loopback round trip, short enough that
            // quitting never feels hung. This runs on the main thread, so it is capped.
            for (int i = 0; i < 6 && !closed; ++i)
            {
                while (enet_host_service(host_, &ev, 50) > 0)
                {
                    if (ev.type == ENET_EVENT_TYPE_DISCONNECT) { closed = true; break; }
                    if (ev.type == ENET_EVENT_TYPE_RECEIVE) enet_packet_destroy(ev.packet);
                }
            }
            DebugLog(std::string("[net] disconnect: ") + (closed ? "graceful (the far end acknowledged every queued reliable"
                     " message, then the DISCONNECT)" : "NOT confirmed within ~300 ms - the peer is reset (the far end learns by"
                     " timeout; messages it had not acknowledged may be lost)") + " (mmo5: disconnect_later)");
            if (!closed)
                enet_peer_reset(peer_);
            peer_ = 0;
        }
        if (host_ != 0)
        {
            UdpHarvest();   /* M13: this host's datagram counts are kept for the REPORT */
            enet_host_destroy(host_);
            host_ = 0;
        }
        SbLinkGone("the link was closed");
        state_ = LINK_DOWN;
    }

    /* B12-f (review-b12e H-2): THE ABRUPT CLOSE, with no service wait. enet_peer_reset drops the peer
       locally and silently - the far end learns of it by timeout, which is the right trade for a peer that
       never finished connecting or has stopped answering. Disconnect() above stays the graceful path and is
       what an UP link still gets. Idempotent, and the destructor's Disconnect() after this one is a no-op
       because both pointers are already 0. */
    void Abort()
    {
        Guard g(this);   /* T-1118 (a): the link's lock */
        if (peer_ != 0) { enet_peer_reset(peer_); peer_ = 0; }
        if (host_ != 0) { UdpHarvest(); enet_host_destroy(host_); host_ = 0; }
        SbLinkGone("the link was aborted");
        state_ = LINK_DOWN;
    }

    // Push queued packets out immediately. Needed because a BYE sent in the same tick as
    // a disconnect would otherwise still be sitting in the queue (F069).
    void Flush()
    {
        Guard g(this);   /* T-1118 (a): the link's lock */
        SbDrain();   /* M16: what waits goes to ENet first, while its queue has room */
        BundleSealAll();   /* M13: and the open bundles, before ENet transmits */
        if (host_) enet_host_flush(host_);
        // PROBE-START: P199 - what left in the flush
        P199Walk();
        // PROBE-END: P199
    }

    void Poll(std::vector<Message>* out)
    {
        Guard g(this);   /* T-1118 (a): the link's lock */
        if (host_ == 0) return;
        /* T-1168 (c) TEST-ONLY control: under `netthrottle on` a link that adopted the far end's terms (the world server sets the shipped
           ones at its connect) gets ENet's defaults back - once per adoption, as the far end sends its terms only at connect or a switch */
        if (peer_ != 0 && peer_->state == ENET_PEER_STATE_CONNECTED && ::InterlockedCompareExchange(&s_ntOff, 0, 0) == 0
            && netthrottle::OnNeedsReapply(netthrottle::kOn, peer_->packetThrottleAcceleration, peer_->packetThrottleDeceleration))
        {
            DebugLog(netthrottle::ReapplyLine("[NET]", peer_->packetThrottleAcceleration, peer_->packetThrottleDeceleration));
            NtApplyPeer(peer_, netthrottle::kOn);
        }

        /* M13: everything handed over since the last pass leaves now, one packet per lane - the first enet_host_service
           below is where ENet transmits (it held every packet until then anyway), so bundling adds no delay. */
        BundleSealAll();
        ENetEvent ev;
        // 0 timeout: never block the game's main thread.
        while (enet_host_service(host_, &ev, 0) > 0)
        {
            switch (ev.type)
            {
            case ENET_EVENT_TYPE_CONNECT:
                peer_  = ev.peer;
                state_ = LINK_UP;
                ++connectGen_;   /* P7v: the EDGE, countable even when a DISCONNECT and a CONNECT land in one Poll */
                bundle_ = false;   /* M13: a new connection bundles only after its own WELCOME */
                lfJoin_ = livefirst::Joiner();   /* T-1118 (b): nothing half joined carries over */
                lfHandOnUp_.Reset();
                // The HOST is always peer 0, everywhere. T019 found the client labelling
                // the host as peer 1 - the same id the client itself holds - so an
                // inbound message appeared to come from the receiver. Ownership records
                // keyed on that id would have been silently wrong.
                ev.peer->data = hosting_ ? (void*)(size_t)(nextPeerId_++)
                                         : (void*)(size_t)0;
                DebugLog("[net] peer connected (link UP), remote peer id "
                         + N((long long)(size_t)ev.peer->data) + ", MTU " + N((long long)ev.peer->mtu));   /* T-1572: the MTU both ends agreed (the smaller of the two) */
                if (tLimit_ != 0 || tMinMs_ != 0 || tMaxMs_ != 0)
                {
                    /* link1 (T416): the game link outlasts a world load - see src/common/gamelink.h */
                    enet_peer_timeout(ev.peer, tLimit_, tMinMs_, tMaxMs_);
                    DebugLog("[net] link1: peer timeouts set - limit " + N(tLimit_) + ", minimum " + N(tMinMs_)
                             + " ms, maximum " + N(tMaxMs_) + " ms (a world load stalls this socket; ENet's 5 s default dropped a test run's link)");
                }
                lfRate_.ForgetRoundTrip();   /* T-1168 (c): the lowest round trip is this connection's own */
                lfRateSure_.ForgetRoundTrip(); lfPace_ = livefirst::Pace();   /* and whether its line is full */
                if (::InterlockedCompareExchange(&s_ntOff, 0, 0) != 0)   /* T-1168 (c): the shipped terms, set now the connection is complete (never before: protocol.c 960-962) */
                {
                    NtApplyPeer(ev.peer, netthrottle::kShippedMode);
                    DebugLog(netthrottle::ShippedLine("[NET]"));
                }
                break;

            case ENET_EVENT_TYPE_DISCONNECT:
                DebugLog("[net] peer disconnected (link DOWN)");
                peer_  = 0;
                state_ = LINK_DOWN;
                ++connectGen_;   /* P7v: the other half of the same edge counter */
                SbLinkGone("the link went down");   /* M16 */
                break;

            case ENET_EVENT_TYPE_RECEIVE:
                Decode(&ev, out);
                enet_packet_destroy(ev.packet);
                break;

            default:
                break;
            }
        }
        // PROBE-START: P199 - what left in the service calls above
        P199Walk();
        // PROBE-END: P199
        SbDrain();   /* M16: what waits goes out as ENet's queue drains */
    }

    bool Send(unsigned int /*peer*/, MsgType type, const char* data, size_t len, Channel ch)
    {
        Guard g(this);   /* T-1118 (a): the link's lock */
        if (host_ == 0 || peer_ == 0 || state_ != LINK_UP) return false;
        nettally::CountOut(tallyLink_, (unsigned int)type, kHeaderBytes + len);   /* what this link was handed, by type (sent now or waiting) */

        std::vector<char> buf(kHeaderBytes + len);
        buf[0] = (char)(unsigned char)type;
        unsigned int n = (unsigned int)len;
        std::memcpy(&buf[1], &n, 4);
        if (len) std::memcpy(&buf[kHeaderBytes], data, len);

        enet_uint32 flags = (ch == CH_RELIABLE)
            ? ENET_PACKET_FLAG_RELIABLE
            : ENET_PACKET_FLAG_UNSEQUENCED;   // MOVE is latest-wins; ordering costs latency

        (void)flags;
        /* M16 (T-197): while ENet's queue for this link is under the bound, a reliable message goes straight out when
           nothing waits, and an unreliable MOVE or STATE goes straight out past whatever waits (it promises no order);
           otherwise the message WAITS here (a MOVE or STATE keeps only the newest per character, everything else is never
           dropped) and goes out from Poll/Flush - sendbound.h. true = sent or waiting, as 'queued' always meant here. */
        coopsb::Item it; it.type = (unsigned int)type; it.channel = (int)ch;
        it.cls = coopsb::ClassOf((unsigned int)type, data, len, liveDir_, &it.key);   /* M16 fold 2: by link */
        if (box_.LiveFirst())   /* T-1118 (b): the world-server link - live messages first, big ones in pieces (sendbound.h, livefirst.h) */
        {
            it.line = livefirst::LineOf((unsigned int)type, data, len, livefirst::kDirUp);
            it.bySender = livefirst::SubjectsOf((unsigned int)type, data, len, livefirst::kDirUp, &it.subjects, &it.origin) == livefirst::kSubjSender;   /* the per-character gate: every character it names (sendbound.h) */
            it.barrier = livefirst::IsBarrier((unsigned int)type, livefirst::kDirUp);
            it.kind = livefirst::KindOf((unsigned int)type, data, len, livefirst::kDirUp);   /* T-1118 (c): measured (the BULK line, sendbound.h) */
            it.listOnly = livefirst::ListOnly((unsigned int)type, data, len, livefirst::kDirUp);
            if (lfHandOn_ && (unsigned int)type == livefirst::kMsgChunk && ch == CH_RELIABLE)   /* stage 2: a joiner's piece the bridge hands on (never cut again) */
                coopsb::HandOnItem(&lfHandOnUp_, data, len, livefirst::kDirUp, &it);   /* its line, its barrier, and what a big live message's last piece holds back */
            it.len = buf.size();
            LfTick();
        }
        // PROBE-START: P199 - a live message on a world-server link is stamped now, at the hand-over
        const double p199t0 = (box_.LiveFirst() && it.line == livefirst::kLineLive) ? LfNow() : 0.0;
        // PROBE-END: P199
        bool superseded = false;
        if (box_.Direct(NetCount(), NetBytes(), it, &superseded))
        {
            if (superseded) ++sbCoalesced_;   /* an older waiting value of this character was removed: this one replaces it */
            if (it.line == livefirst::kLineLive && ch == CH_RELIABLE && !box_.LastDirectBulk()) LfAheadNote();   /* a BULK frame is not timed as live */
            // PROBE-START: P199 - the stamp goes with the frame into its packet or bundle (the original line follows the hand-over)
            p199Cur_ = P199Open(box_.LastDirectBulk() ? 0.0 : p199t0, (unsigned int)type, data, len);   /* a BULK frame is not timed */
            const int p199i = p199Cur_;
            const bool p199ok = SendNow(ch, buf);
            p199Cur_ = -1; p199_.LoseIfNew(p199i);
            if (!p199ok) return false;
            // PROBE-END: P199
            ++sbDirect_;
            return true;
        }
        it.bytes.swap(buf);
        // PROBE-START: P199 - a live frame that waits carries its hand-over time
        it.p199At = (ch == CH_RELIABLE || !box_.Paced()) ? p199t0 : 0.0;   /* not a position waiting for its turn on a full line */
        // PROBE-END: P199
        if (box_.Put(it)) ++sbCoalesced_;
        ++sbWaited_;
        if (box_.Count() > sbWaitMax_) sbWaitMax_ = box_.Count();
        SbEdgeLog();
        return true;
    }

    /* M13: one whole frame toward ENet. While bundling is on (the world-server link after a WELCOME of the same protocol)
       it joins its lane's open bundle, which leaves when the bundles are sealed right before ENet transmits (Poll, Flush,
       Disconnect); a bundle with no room left, and a frame too large to share a packet, go to ENet at once - the open
       bundle first, so the guaranteed lane keeps its order. false = ENet refused the frame itself; a refused bundle is
       counted bundle[sendFailed] (src/common/sendbundle.h). */
    bool SendNow(Channel ch, const std::vector<char>& buf)
    {
        if (host_ == 0 || peer_ == 0 || buf.empty()) return false;
        // PROBE-START: P199 - the frame's own packet carries the stamp being handed over (the original line, through P199Sent)
        if (!bundle_) return P199Sent(SendPacket(ch, &buf[0], buf.size()));
        // PROBE-END: P199
        std::vector<char> first; size_t firstEntries = 0;
        const int r = col_.Offer(coopbundle::LaneOf((int)ch), &buf[0], buf.size(), coopbundle::Budget(peer_->mtu, host_->checksum != 0), &first, &firstEntries, &bnTally_);
        if (firstEntries != 0) BundleSend(ch, first, firstEntries);
        // PROBE-START: P199 - alone: its own packet carries the stamp; taken: the stamp waits with the lane's open bundle (the original line, through P199Sent)
        if (r == coopbundle::kAlone) return P199Sent(SendPacket(ch, &buf[0], buf.size()));
        if (p199Cur_ >= 0) p199_.Hold(p199Cur_, coopbundle::LaneOf((int)ch));
        // PROBE-END: P199
        return true;
    }
    /* M13: a sealed bundle (or the one message an open bundle held) to ENet; a refusal loses every message in it - counted
       and logged (the first 5 and every 100th). */
    void BundleSend(Channel ch, const std::vector<char>& frame, size_t entries)
    {
        // PROBE-START: P199 - a bundle's packet carries the stamps of the lane's open bundle; a refused bundle loses them (the original line, plus the stamps)
        if (!frame.empty() && SendPacket(ch, &frame[0], frame.size())) { p199_.LaneOnPacket(coopbundle::LaneOf((int)ch), p199LastPkt_); return; }
        p199_.LoseLane(coopbundle::LaneOf((int)ch));
        // PROBE-END: P199
        bnSendFailed_ += (long long)entries;
        if (coopsbLogThis(bnSendFailed_))
            ErrorLog("[net] ENet REFUSED a bundle of " + N((long long)entries) + " message(s), " + N((long long)frame.size()) + " bytes, on the "
                     + std::string(ch == CH_RELIABLE ? "guaranteed" : "unreliable") + " lane of the " + SbLinkName() + " - they are lost (counted bundle[sendFailed])");
    }
    /* M13: both lanes' open bundles to ENet, guaranteed lane first. */
    void BundleSealAll()
    {
        if (col_.OpenEntries() == 0) return;
        for (int lane = 0; lane < coopbundle::kLanes; ++lane)
        {
            std::vector<char> f;
            const size_t n = col_.Seal(lane, &f, &bnTally_);
            if (n != 0) BundleSend(lane == coopbundle::kLaneReliable ? CH_RELIABLE : CH_UNRELIABLE, f, n);
        }
    }
    /* M16 + M13: what ENet holds for this link, plus the open bundles it is about to get - what the send bound weighs. */
    long long NetCount() const { return netq_.count + (long long)col_.OpenPackets(); }
    long long NetBytes() const { return netq_.bytes + (long long)col_.OpenBytes(); }
    /* M16: one whole frame (a message or a bundle) to ENet as one packet, counted in netq_ until ENet frees it. */
    bool SendPacket(Channel ch, const char* data, size_t len)
    {
        if (host_ == 0 || peer_ == 0 || data == 0 || len == 0) return false;
        const enet_uint32 flags = (ch == CH_RELIABLE) ? ENET_PACKET_FLAG_RELIABLE : ENET_PACKET_FLAG_UNSEQUENCED;   // MOVE is latest-wins; ordering costs latency
        ENetPacket* pkt = enet_packet_create(data, len, flags);
        if (pkt == 0) return false;
        pkt->userData = &netq_; pkt->freeCallback = &SbOnPacketFree;
        ++netq_.count; netq_.bytes += (long long)len;
        if (enet_peer_send(peer_, (enet_uint8)ch, pkt) != 0)
        {
            enet_packet_destroy(pkt);   /* the free callback takes it back off netq_ */
            return false;
        }
        // PROBE-START: P199 - the packet ENet took last
        p199LastPkt_ = pkt;
        // PROBE-END: P199
        ++sent_;
        bytesOut_ += (unsigned long long)len;   /* ByteCounts: every packet handed to ENet, a bundle once */
        return true;
    }
    void SbDrain()
    {
        if (host_ == 0 || peer_ == 0 || state_ != LINK_UP) return;
        LfTick();   /* T-1118 (b): the clock and the budget for this drain */
        coopsb::Item x;
        while (box_.Take(NetCount(), NetBytes(), &x))
        {
            if (box_.LiveFirst()) LfTaken(x);
            // PROBE-START: P199 - a live frame that waited keeps its hand-over stamp (the original line follows the hand-over)
            p199Cur_ = P199OpenFrame(x.line == livefirst::kLineLive ? x.p199At : 0.0, x.bytes);   /* a BULK frame is not timed */
            const int p199i = p199Cur_;
            if (!SendNow((Channel)x.channel, x.bytes)) ++sbSendFailed_;
            p199Cur_ = -1; p199_.LoseIfNew(p199i);
            // PROBE-END: P199
        }
        SbEdgeLog();
    }
    /* T-1118 (b): THE LIVE-FIRST MODE'S CLOCK AND BUDGET. The drain rate is what ENet let go (acknowledged) per second while record
       pieces waited; ENet holds a reliable packet until it is acknowledged, so the budget covers a round trip plus 100 ms of it
       (T-1168 design (c): the link's LOWEST round trip since it connected - livefirst::Rate::BudgetLowest).
       T-1168 (pull request 4 task 6): a window in which any other frame waited in the send line (introductions, live, BULK, held) is
       measured too, but may only raise the rate (livefirst::Rate) - so entering an area no longer leaves the budget at its floor. */
    static double LfNow()
    {
        LARGE_INTEGER c, f; ::QueryPerformanceCounter(&c); ::QueryPerformanceFrequency(&f);
        return f.QuadPart > 0 ? (double)c.QuadPart / (double)f.QuadPart : 0.0;
    }
    void LfTick()
    {
        if (!box_.LiveFirst()) return;
        const double now = LfNow();
        box_.SetNow(now);
        lfRate_.Note(now, netq_.freedBytes, box_.RestWaiting(), box_.Count() > 0);   /* T-1168: other frames waiting count, raise-only */
        if (peer_ != 0) lfRate_.NoteRoundTrip(now, (double)peer_->roundTripTime / 1000.0);   /* T-1168 (c): the lowest, not the current one (it grows with the queue) */
        box_.SetBudget(lfRate_.BudgetLowest());
        if (peer_ == 0) return;
        /* a full line (livefirst.h Pace): the budget from the guaranteed bytes alone, and positions take turns with them (sendbound.h SetPace) */
        lfRateSure_.Note(now, netq_.freedSure, box_.RestWaiting(), box_.Count() > box_.LooseCount());
        if (!lfPace_.Full()) lfRateSure_.NoteRoundTrip(now, (double)peer_->roundTripTime / 1000.0);   /* a full line's queue stands for minutes: its round trip is no line's, and would raise the budget that makes it */
        livefirst::Pace::Counts pc; pc.answered = netq_.freedSure; pc.loose = netq_.freedBytes - netq_.freedSure; pc.replaced = box_.PositionsReplaced(); pc.sent = peer_->reliableSent; pc.unanswered = peer_->reliableLost; pc.late = peer_->reliableLate;
        lfPace_.Note(now, pc, (long long)peer_->reliableDataInTransit, box_.Count() > box_.LooseCount(), box_.PositionWaitNow());
        if (lfPace_.Full()) box_.SetBudget(lfRateSure_.BudgetLowest());
        box_.SetPace(lfPace_.Full(), lfPace_.PositionsPerSec());
    }
    /* What a live message handed over now waits behind in ENet: the bytes ENet has not put on the wire for this link (both of its
       outgoing lists; each command's fragmentLength is its share of a packet, a resend waiting there included) and the open bundles it
       is about to get. NetBytes() (the budget's count) also holds packets sent and not yet acknowledged; they are left out here, yet
       they can hold a new guaranteed send back: ENet sends no further reliable command while the reliable bytes in flight plus that
       command's would pass its window (third_party/enet/protocol.c, enet_protocol_check_outgoing_commands), so with the window full a
       live message also waits for acknowledgements (up to about a round trip) and this estimate is then low. */
    long long LfUnsentBytes() const
    {
        long long b = (long long)col_.OpenBytes();
        if (peer_ == 0) return b;
        for (ENetListIterator i = enet_list_begin(&peer_->outgoingCommands); i != enet_list_end(&peer_->outgoingCommands); i = enet_list_next(i))
            b += (long long)((ENetOutgoingCommand*)i)->fragmentLength;
        for (ENetListIterator i = enet_list_begin(&peer_->outgoingSendReliableCommands); i != enet_list_end(&peer_->outgoingSendReliableCommands); i = enet_list_next(i))
            b += (long long)((ENetOutgoingCommand*)i)->fragmentLength;
        return b;
    }
    /* A live message handed to ENet: how long it should wait there behind what ENet has not sent yet, at the measured drain rate. */
    void LfAheadNote()
    {
        const double r = lfRate_.BytesPerSec();
        const long long ahead = LfUnsentBytes();
        if (r <= 0.0 || ahead <= 0) return;
        const long long ms = (long long)((double)ahead * 1000.0 / r);
        if (ms > lfAheadMaxMs_) lfAheadMaxMs_ = ms;
    }
    /* One frame Take handed over: a live one is measured; the first piece of a cut frame is said (the first 5 and every 100th). */
    void LfTaken(const coopsb::Item& x)
    {
        if (x.line == livefirst::kLineLive && x.channel == (int)CH_RELIABLE) { LfAheadNote(); return; }
        if (x.type != livefirst::kMsgChunk || x.bytes.size() <= livefirst::kFrameHeader + livefirst::kChunkHeader) return;
        unsigned int total = 0, at = 0;
        std::memcpy(&total, &x.bytes[livefirst::kFrameHeader], 4);
        std::memcpy(&at, &x.bytes[livefirst::kFrameHeader + 4], 4);
        if (at != 0 || !coopsbLogThis(++lfCutLines_)) return;
        DebugLog("[net] a " + N((long long)total) + "-byte message (type " + N((long long)(unsigned char)x.bytes[livefirst::kFrameHeader + livefirst::kChunkHeader])
                 + ") goes to the world server in at least " + N((long long)livefirst::ChunkCount(total)) + " pieces of up to " + N((long long)livefirst::kChunkBytes)
                 + " bytes, each at most the room left under the budget; live messages go before its pieces, which go while ENet holds under " + N(box_.Budget()) + " bytes (measured drain "
                 + N((long long)(lfRate_.BytesPerSec() / 1024.0)) + " KB/s; cut message " + N(lfCutLines_) + "; the first 5 and every 100th are logged; liveFirst[...] on the REPORT line)");
    }
    // PROBE-START: P199 - the stamps' helpers - every caller holds the link's lock (the free callback runs inside ENet calls made under it)
    int P199Open(double t0, unsigned int type, const char* payload, size_t n)
    {
        if (t0 <= 0.0) return -1;
        return p199_.Open(t0, type, p199::InnerOf(type, payload, n, livefirst::kDirUp), LfUnsentBytes());
    }
    int P199OpenFrame(double t0, const std::vector<char>& f)
    {
        if (t0 <= 0.0 || f.empty()) return -1;
        return p199_.Open(t0, (unsigned int)(unsigned char)f[0], p199::InnerOfFrame(f, livefirst::kDirUp), LfUnsentBytes());
    }
    bool P199Sent(bool ok)
    {
        if (ok && p199Cur_ >= 0) p199_.OnPacket(p199Cur_, p199LastPkt_);
        return ok;
    }
    /* Right after an ENet call that transmits: a stamped packet no longer in the peer's two outgoing lists has gone on the wire. */
    void P199Walk()
    {
        if (peer_ == 0 || !p199_.Any()) return;
        p199_.WalkBegin();
        if (!p199_.Walking()) return;
        for (ENetListIterator i = enet_list_begin(&peer_->outgoingCommands); i != enet_list_end(&peer_->outgoingCommands); i = enet_list_next(i))
            p199_.Seen(((ENetOutgoingCommand*)i)->packet);
        for (ENetListIterator i = enet_list_begin(&peer_->outgoingSendReliableCommands); i != enet_list_end(&peer_->outgoingSendReliableCommands); i = enet_list_next(i))
            p199_.Seen(((ENetOutgoingCommand*)i)->packet);
        p199_.WalkEnd(LfNow());
        p199Rtt_ = (long long)peer_->roundTripTime;
    }
    /* With the REPORT (the own link: SendBoundToken; the bridge's links: TakeLiveWaits) - one window per call. */
    void P199Report()
    {
        if (peer_ != 0) p199Rtt_ = (long long)peer_->roundTripTime;
        std::vector<std::string> l;
        p199_.Report(lfHandOn_ ? "bridge" : "own", "walk", p199Rtt_, LfNow(), &l);
        for (size_t i = 0; i < l.size(); ++i) DebugLog(l[i]);
    }
    // PROBE-END: P199
    void SbEdgeLog()
    {
        const int e = box_.Edge();
        if (e > 0 && coopsbLogThis(++sbEpisodes_))
        {
            /* T742: one message bigger than the byte bound (a zone record over 1 MB) fills ENet's queue on its own - said so */
            const std::string held = (netq_.count == 1 && netq_.bytes > coopsb::kNetBytesMax)
                ? "one large message (" + N(netq_.bytes) + " bytes) is going out in ENet"
                : N(netq_.count) + " packet(s) / " + N(netq_.bytes) + " bytes wait in ENet";
            DebugLog(std::string("[net] the ") + SbLinkName() + " is CONGESTED - " + held + " (full at "
                     + N(coopsb::kNetCountMax) + " / " + N(coopsb::kNetBytesMax) + "). Reliable messages WAIT in order; an unreliable MOVE or STATE passes them and waits only while ENet's"
                     " queue is full, or for its turn while the line itself is full, newest per character; nothing reliable is dropped (episode " + N(sbEpisodes_) + "; the first 5 and every 100th are logged)");
        }
        else if (e < 0 && coopsbLogThis(sbEpisodes_))
            DebugLog(std::string("[net] the ") + SbLinkName() + " is no longer congested - every waiting message has gone to ENet (episode " + N(sbEpisodes_) + ")");
        if (box_.GrowthMark())
            DebugLog("[net] " + N(box_.Count()) + " message(s), " + N(box_.Bytes()) + " bytes WAIT on the " + SbLinkName() + " and it is still growing - none is dropped");
    }
    /* T742: which link a line is about - liveDir_ is kDirUp only on the world-server link (SetStoreLink) */
    const char* SbLinkName() const { return liveDir_ == coopsb::kDirUp ? "world-server link" : "session link"; }
    static bool coopsbLogThis(long long n) { return n >= 1 && (n <= 5 || (n % 100) == 0); }
    void SbLinkGone(const char* why)
    {
        // PROBE-START: P199 - stamps not yet in a packet go with the link (a packet's go with it when ENet frees it unsent)
        p199_.LoseNotOut();
        // PROBE-END: P199
        bundle_ = false;   /* M13: the next connection bundles only after its own WELCOME */
        lfJoin_ = livefirst::Joiner();   /* T-1118 (b): a message half joined goes with the link */
        lfHandOnUp_.Reset();
        const long long n = box_.Clear() + col_.Clear();   /* M13: the open bundles' messages were waiting to go too */
        if (box_.Edge() < 0 && coopsbLogThis(sbEpisodes_))   /* T742: an episode still open when the link goes ends here, logged */
            DebugLog(std::string("[net] the ") + SbLinkName() + "'s congestion episode " + N(sbEpisodes_) + " ended with the link (" + why + ")");
        if (n <= 0) return;
        sbDropped_ += n;
        DebugLog(std::string("[net] ") + why + " - " + N(n) + " waiting message(s) on the " + SbLinkName() + " went with it (ENet drops its own queue the same way); counted sendBound[droppedAtClose]");
    }
    /* M13: see transport.h. Only the world-server link bundles; turning it off sends what is open first. */
    void SetBundling(bool on)
    {
        Guard g(this);   /* T-1118 (a): the link's lock */
        const bool want = on && liveDir_ == coopsb::kDirUp && host_ != 0 && peer_ != 0 && state_ == LINK_UP;
        if (!want) { BundleSealAll(); bundle_ = false; return; }
        if (bundle_) return;
        bundle_ = true;
        if (coopsbLogThis(++bnLinksOn_))
            DebugLog("[net] the " + std::string(SbLinkName()) + " now sends the messages of each pass as one packet per lane - bundles of at most "
                     + N((long long)coopbundle::Budget(peer_->mtu, host_->checksum != 0)) + " bytes (ENet's one-command limit at this link's MTU of "
                     + N((long long)peer_->mtu) + "); larger messages and the handshake go alone (link " + N(bnLinksOn_) + "; the first 5 and every 100th are logged)");
    }
    /* M13: ENet's datagram counters for this host, added up here and reset there (ENet's are 32-bit and never reset themselves). */
    void UdpHarvest()
    {
        if (host_ == 0) return;
        udpPackets_ += (long long)host_->totalSentPackets; udpBytes_ += (long long)host_->totalSentData;
        host_->totalSentPackets = 0; host_->totalSentData = 0;
    }
    /* M13: bundle[packets,bundles,bundled,bytesSaved,single,alone,sendFailed,recvBundles,recvBundled,recvBad,udpPackets,udpBytes],
       all since this transport was created - see sendbundle.h. packets = ENet packets this link sent (each bundle, each message
       that went on its own); bundles / bundled = bundles sent and the messages inside them; bytesSaved = their SavedBytes;
       single = open bundles that held one message (sent as its own frame); alone = messages too large to share a packet, or
       the handshake; sendFailed = messages in bundles ENet refused; recvBundles / recvBundled = bundles received and the
       messages in them; recvBad = bundles refused whole; udpPackets / udpBytes = what ENet put on the wire for this link. */
    std::string BundleToken()
    {
        Guard g(this);   /* T-1118 (a): the link's lock */
        if (liveDir_ != coopsb::kDirUp) return std::string();
        UdpHarvest();
        return " bundle[packets,bundles,bundled,bytesSaved,single,alone,sendFailed,recvBundles,recvBundled,recvBad,udpPackets,udpBytes]="
             + N((long long)sent_) + "," + N(bnTally_.bundles) + "," + N(bnTally_.bundled) + "," + N(bnTally_.saved) + "," + N(bnTally_.single)
             + "," + N(bnTally_.alone) + "," + N(bnSendFailed_) + "," + N(bnRecvBundles_) + "," + N(bnRecvBundled_) + "," + N(bnRecvBad_)
             + "," + N(udpPackets_) + "," + N(udpBytes_);
    }
    /* sendBound[waitNow,waitBytesNow,waitMax,netQueued,netBytes,direct,waited,coalesced,episodes,droppedAtClose,sendFailed] - see sendbound.h;
       waitMax = the most waiting since the previous REPORT; netQueued/netBytes = what ENet holds for this link now. */
    void SetStoreLink() { Guard g(this); liveDir_ = coopsb::kDirUp; box_.SetLiveFirst(true); if (tallyLink_ == nettally::kLinkSession) tallyLink_ = nettally::kLinkWorld; }   /* T-1118 (b): live first, big messages in pieces */   /* M16 fold 2: see transport.h */
    void SetHandOnPieces() { Guard g(this); lfHandOn_ = true; }   /* T-1118 (b) stage 2: the host's bridge - see transport.h */
    void SetTrafficLink(int link) { Guard g(this); tallyLink_ = link; }   /* the [NET] TRAFFIC REPORT line this link is counted on - see transport.h */
    /* TEST ONLY (benchcapkbs=<n>; absent = off): ENet's own bandwidth limit, <n> KB/s (1000 bytes) in and out, on the host made just
       now, so a bench can see a game on a slow line. ENet paces what it sends and tells the far end what it may send here. */
    void BenchCap()
    {
        const int kbs = ConfigBenchCapKbs();
        if (host_ == 0 || kbs <= 0) return;
        enet_host_bandwidth_limit(host_, (enet_uint32)kbs * 1000u, (enet_uint32)kbs * 1000u);
        DebugLog("[net] TEST ONLY: benchcapkbs=" + N((long long)kbs) + " - ENet's bandwidth limit on this " + std::string(nettally::LinkName(tallyLink_))
                 + " link is " + N((long long)kbs) + " KB/s in and out");
    }
    /* T-540 fold 3 (transport.h): nothing waits on the line and ENet's queue has room - sendbound.h Direct's own test for a reliable
       message off the live-first mode (the session link). */
    bool ReliableSendsNow()
    {
        Guard g(this);   /* T-1118 (a): the link's lock */
        return box_.Count() == 0 && !coopsb::Outbox::NetFull(NetCount(), NetBytes());
    }

    std::string SendBoundToken()
    {
        Guard g(this);   /* T-1118 (a): the link's lock */
        const long long wm = sbWaitMax_; sbWaitMax_ = box_.Count();
        return " sendBound[waitNow,waitBytesNow,waitMax,netQueued,netBytes,direct,waited,coalesced,episodes,droppedAtClose,sendFailed]="
             + N(box_.Count()) + "," + N(box_.Bytes()) + "," + N(wm) + "," + N(netq_.count) + "," + N(netq_.bytes) + "," + N(sbDirect_)
             + "," + N(sbWaited_) + "," + N(sbCoalesced_) + "," + N(sbEpisodes_) + "," + N(sbDropped_) + "," + N(sbSendFailed_) + LfToken() + UpLineToken();
    }

    /* upLine[full,fullTimes,lineKBs,posWaitMs,stateWaitMs] on the world-server link only: whether this game's line TO the world server is full now, how often it became
       full since the connection began, what it delivers (livefirst.h Pace), and the longest a position and a health
       state waited for its turn since the last REPORT. The other way is the world server's own lineState[...]. */
    std::string UpLineToken()
    {
        if (!box_.LiveFirst()) return std::string();
        return " upLine[full,fullTimes,lineKBs,posWaitMs,stateWaitMs]=" + N(lfPace_.Full() ? 1 : 0) + "," + N((long long)lfPace_.Times()) + "," + N((long long)(lfPace_.LinePerSec() / 1024.0))
             + "," + N((long long)(box_.TakePositionWaitMax() * 1000.0)) + "," + N((long long)(box_.TakeStateWaitMax() * 1000.0));
    }

    /* T-1118 (b): liveFirst[piecesOut,cutOut,piecesIn,joinedIn,joinFault,joinDup,livePassed,liveWaited,barrierHeld,liveWaitMaxMs,aheadMaxMs,budget,rateKBs,announceQueued,announceSent,announceMaxWaitMs,gateHeld]
       on the world-server link only (absent elsewhere). piecesOut / cutOut = CHUNK messages sent and the messages cut into them;
       piecesIn / joinedIn = CHUNKs received and the messages joined from them; joinFault = CHUNKs refused (a half-joined message is
       lost with each, livefirst.h JoinWord); joinDup = repeated pieces ignored; livePassed = live messages sent while a record or
       its pieces waited ahead of them; liveWaited / liveWaitMaxMs = live messages that waited in the line and the longest wait since
       the last REPORT; barrierHeld = holds behind a barrier; aheadMaxMs = the longest a live message should wait in ENet behind the
       bytes ENet had not yet sent when it was handed over (/ measured rate) since the last REPORT; budget = record bytes ENet may hold now; rateKBs = the
       measured drain rate; announceQueued / announceSent = character announcements (CONTEXT, SPAWN, APPEARANCE, CLOTHING) that waited on the ANNOUNCE line /
       left it, announceMaxWaitMs = the longest an announcement waited there since the last REPORT, gateHeld = live messages held
       behind an announcement of a character they name (sendbound.h; their wait counts in liveWaited / liveWaitMaxMs).
       T-1118 (c), appended (livefirst.h BulkTokenNames): bulkQueued / bulkSent = frames that waited on / left the BULK line, bulkHeld =
       live messages held behind a waiting BULK frame naming their character, bulkBySize / bulkByShare / bulkBySticky = frames moved off
       the LIVE line by each reason, bulkMaxWaitMs = the longest a BULK frame waited, liveAheadMaxBytes = the most bytes ENet held when
       a guaranteed live message was handed to it (both maxima since the last REPORT). */
    std::string LfToken()
    {
        if (!box_.LiveFirst()) return std::string();
        // PROBE-START: P199 - the own link's window, with its REPORT
        P199Report();
        // PROBE-END: P199
        box_.DrainStats(&lfStats_);
        const std::string t = " liveFirst[piecesOut,cutOut,piecesIn,joinedIn,joinFault,joinDup,livePassed,liveWaited,barrierHeld,liveWaitMaxMs,aheadMaxMs,budget,rateKBs,announceQueued,announceSent,announceMaxWaitMs,gateHeld"
             + livefirst::BulkTokenNames() + "]="
             + N(lfStats_.chunks) + "," + N(lfStats_.cutFrames) + "," + N(lfChunksIn_) + "," + N(lfJoinedIn_) + "," + N(lfJoinFault_) + "," + N(lfJoinDup_)
             + "," + N(lfStats_.livePassed) + "," + N(lfStats_.liveWaited) + "," + N(lfStats_.barrierHeld) + "," + N((long long)(lfStats_.liveWaitMaxSec * 1000.0))
             + "," + N(lfAheadMaxMs_) + "," + N(box_.Budget()) + "," + N((long long)(lfRate_.BytesPerSec() / 1024.0))
             + "," + N(lfStats_.announceQueued) + "," + N(lfStats_.announceSent) + "," + N((long long)(lfStats_.announceWaitMaxSec * 1000.0)) + "," + N(lfStats_.gateHeld)
             + livefirst::BulkTokenValues(lfStats_);
        lfStats_.liveWaitMaxSec = 0.0; lfStats_.announceWaitMaxSec = 0.0; lfAheadMaxMs_ = 0;   /* the maxima restart at each REPORT */
        lfStats_.RestartBulkMaxima();
        return t;
    }
    /* The host's bridge reads its own world-server links here (transport.h TakeLiveWaits); their SendBoundToken is never read, so the
       ahead maximum restarts here instead. */
    bool TakeLiveWaits(LiveWaits* out)
    {
        Guard g(this);   /* the link's lock */
        if (out == 0 || !box_.LiveFirst()) return false;
        // PROBE-START: P199 - a bridge link's window, with the bridge's REPORT (or its pair's close)
        P199Report();
        // PROBE-END: P199
        livefirst::Stats d; box_.DrainStats(&d); lfStats_.Add(d);
        out->livePassed = d.livePassed; out->liveWaited = d.liveWaited; out->barrierHeld = d.barrierHeld;
        out->liveWaitMaxMs = (long long)(d.liveWaitMaxSec * 1000.0); out->aheadMaxMs = lfAheadMaxMs_;
        out->budget = box_.Budget(); out->rateBps = (long long)lfRate_.BytesPerSec();
        out->announceQueued = d.announceQueued; out->announceSent = d.announceSent; out->gateHeld = d.gateHeld;
        out->announceMaxWaitMs = (long long)(d.announceWaitMaxSec * 1000.0);
        out->bulkQueued = d.bulkQueued; out->bulkSent = d.bulkSent; out->bulkHeld = d.bulkHeld;   /* T-1118 (c): the BULK line (maxima since the last call) */
        out->bulkBySize = d.bulkBySize; out->bulkByShare = d.bulkByShare; out->bulkBySticky = d.bulkBySticky;
        out->bulkMaxWaitMs = (long long)(d.bulkWaitMaxSec * 1000.0); out->liveAheadMaxBytes = d.liveAheadMaxBytes;
        lfAheadMaxMs_ = 0;
        return true;
    }

    LinkState   State() const       { return state_; }
    BackendId   Backend() const     { return BACKEND_DIRECT; }
    const char* BackendName() const { return "direct (ENet/UDP)"; }

    unsigned int RoundTripMs() const
    {
        Guard g(this);   /* T-1118 (a): the link's lock */
        return (peer_ != 0) ? (unsigned int)peer_->roundTripTime : 0;
    }
    /* P7f (review-p6z H-1): ENet's own count, read straight off the host. */
    unsigned int PeerCount() const
    {
        Guard g(this);   /* T-1118 (a): the link's lock */
        return (host_ != 0) ? (unsigned int)host_->connectedPeers : 0;
    }
    /* T-355 fold 2: see transport.h. peer_ is the one session peer; its data is the id set at CONNECT (0 = the host). */
    bool CurrentPeerId(unsigned int* out) const
    {
        Guard g(this);   /* T-1118 (a): the link's lock */
        if (peer_ == 0 || state_ != LINK_UP) return false;
        if (out != 0) *out = (unsigned int)(size_t)peer_->data;
        return true;
    }
    /* P7v: see transport.h. Bumped on every CONNECT and every DISCONNECT this transport observes. */
    unsigned int ConnectGen() const { return connectGen_; }
    /* link1 (T416): see transport.h. Applied at each CONNECT event (host and joiner), and at once to a peer already up. */
    void SetPeerTimeouts(unsigned int limit, unsigned int minimumMs, unsigned int maximumMs)
    {
        Guard g(this);   /* T-1118 (a): the link's lock */
        tLimit_ = limit; tMinMs_ = minimumMs; tMaxMs_ = maximumMs;
        if (peer_ != 0 && state_ == LINK_UP) enet_peer_timeout(peer_, tLimit_, tMinMs_, tMaxMs_);
    }
    /* addr1: see transport.h. peer_ is the host for a joining game (set by Join); ENet already resolved it. */
    std::string PeerHostIp() const
    {
        Guard g(this);   /* T-1118 (a): the link's lock */
        if (peer_ == 0) return std::string();
        char buf[64];
        std::memset(buf, 0, sizeof(buf));
        if (enet_address_get_host_ip(&peer_->address, buf, sizeof(buf) - 1) != 0) return std::string();
        return std::string(buf);
    }
    /* ui1: see transport.h. peer_ is the host for a joining game; lastReceiveTime is set from host->serviceTime (ENet's clock). */
    unsigned int HostSilenceMs() const
    {
        Guard g(this);   /* T-1118 (a): the link's lock */
        if (peer_ == 0 || state_ != LINK_UP) return 0;
        const enet_uint32 now = enet_time_get();
        const enet_uint32 d = now - peer_->lastReceiveTime;   /* ui1: unsigned - a wrap is harmless */
        return (d & 0x80000000u) != 0 ? 0u : (unsigned int)d;   /* a receive stamped after 'now' reads as just heard */
    }
    /* See transport.h. M16's Outbox (box_) holds what is not yet handed to ENet, counted on top. ENet keeps a command in outgoingCommands / outgoingSendReliableCommands until it is sent and a reliable
       one in sentReliableCommands until it is acknowledged; each command is one piece of `fragmentLength` bytes (pings and
       other control commands count as 0 bytes). Read on the thread that services the link, like every other peer_ access. */
    bool SendQueued(long long* packets, long long* bytes) const
    {
        Guard g(this);   /* T-1118 (a): the link's lock */
        if (peer_ == 0 || state_ != LINK_UP) return false;
        ENetList* const lists[3] = { &peer_->outgoingCommands, &peer_->outgoingSendReliableCommands, &peer_->sentReliableCommands };
        long long n = 0, b = 0;
        for (int k = 0; k < 3; ++k)
            for (ENetListIterator it = enet_list_begin(lists[k]); it != enet_list_end(lists[k]); it = enet_list_next(it))
            {
                ++n;
                b += (long long)((const ENetOutgoingCommand*)it)->fragmentLength;
            }
        n += box_.Count(); b += box_.Bytes();   /* M16's own waiting line (sendbound.h Outbox): messages not yet handed to ENet, one whole frame each */
        if (packets != 0) *packets = n;
        if (bytes != 0) *bytes = b;
        return true;
    }
    unsigned long long SentCount() const { Guard g(this); return sent_; }   /* the helper's passes send too */
    unsigned long long RecvCount() const { return recv_; }
    bool ByteCounts(unsigned long long* sent, unsigned long long* recv) const
    {
        Guard g(this);   /* T-1118 (a): the link's lock */
        if (sent != 0) *sent = bytesOut_;
        if (recv != 0) *recv = bytesIn_;
        return true;
    }

    /* T-1118 (a): see transport.h. The helper thread is made at the first kept window and lives as long as this transport;
       between windows it waits on ks_->wake (manual reset: set here at on, reset at off). */
    bool KeepServiced(bool on, linkkeep::Pass* out)
    {
        Guard g(this);
        if (!on)
        {
            ::InterlockedExchange(&ks_->on, 0);   /* under the lock: the helper is not inside a pass, and its next one sees 0 */
            if (ks_->wake != 0) ::ResetEvent(ks_->wake);
            if (out != 0) *out = keepPass_;
            keepPass_ = linkkeep::Pass();
            return true;
        }
        if (host_ == 0 || peer_ == 0 || state_ != LINK_UP) return false;
        if (keepThread_ == 0)
        {
            ks_->wake = ::CreateEventW(0, TRUE, FALSE, 0);
            if (ks_->wake == 0) { ErrorLog("[net] could not make the link helper's event - this link is not kept serviced during saves"); return false; }
            keepThread_ = ::CreateThread(0, 0, &KeepThreadMain, ks_, 0, 0);   /* the helper is handed the block, not the transport */
            if (keepThread_ == 0)
            {
                ::CloseHandle(ks_->wake); ks_->wake = 0;
                ErrorLog("[net] could not start the link helper thread - this link is not kept serviced during saves");
                return false;
            }
        }
        keepPass_ = linkkeep::Pass();
        linkkeep::FrameWatchStart(&ks_->watch, coop::MainFrameCount(), (unsigned int)::GetTickCount());   /* T-1547 review fold 1 */
        ::InterlockedExchange(&ks_->on, 1);
        ::SetEvent(ks_->wake);
        return true;
    }
    /* T-1118 (a) review fold: this backend has a helper, so a refused KeepServiced(true) on an up link means the helper
       could not be started (store.cpp counts that window noHelper, apart from a Steam link's noKeeper). */
    bool KeepHasHelper() const { return true; }

private:
    static DWORD WINAPI KeepThreadMain(LPVOID p) { KeepLoop((KeepShared*)p); return 0; }
    /* T-1118 (a): THE HELPER THREAD. While a window is on it makes one pass about every millisecond (Sleep(1); the system
       timer decides the real step); between windows it waits. It ends only at KeepThreadStop. It touches only its block
       (KeepShared) and reaches the transport only for a pass, which `on` - 0 from KeepThreadStop on - allows. */
    static void KeepLoop(KeepShared* ks)
    {
        for (;;)
        {
            ::WaitForSingleObject(ks->wake, INFINITE);
            if (::InterlockedCompareExchange(&ks->quit, 0, 0) != 0) return;
            ::EnterCriticalSection(&ks->cs);
            if (ks->on != 0)
            {
                /* T-1547 review fold 1: the main thread made no frame for linkkeep::kKeepNoFrameEndMs - its game hangs; the keep ends for
                   this window (on 0, the wake reset as at KeepServiced(false)) so the link times out and its player is judged gone */
                const unsigned int nowMs = (unsigned int)::GetTickCount();
                if (linkkeep::FrameWatchStep(&ks->watch, coop::MainFrameCount(), nowMs, linkkeep::kKeepNoFrameEndMs) != 0)
                {
                    const unsigned int stillMs = linkkeep::FrameWatchStillMs(ks->watch, nowMs);
                    ::InterlockedExchange(&ks->on, 0);
                    ::ResetEvent(ks->wake);
                    ks->owner->keepPass_.noFrameEndMs = (long long)stillMs;
                    DebugLog("[AREAS] keep ended - the game's main thread made no frame for " + N((long long)(stillMs / 1000u))
                             + " s (bound " + N((long long)(linkkeep::kKeepNoFrameEndMs / 1000u)) + " s); this link is no longer serviced, so it times out"
                             " and the world server judges this player gone");
                }
                else ks->owner->KeepPass();
            }
            ::LeaveCriticalSection(&ks->cs);
            ::Sleep(1);
        }
    }
    /* T-1118 (a): ONE PASS, under the lock: the open bundles to ENet, one ENet service with no event (it sends, takes in
       the world server's acknowledgements and data, and acknowledges that data; received packets and any connect or
       disconnect wait inside ENet for the next Poll), then the waiting line into the room the acknowledgements made -
       the same three steps Poll makes, without handing anything over. */
    void KeepPass()
    {
        if (host_ == 0 || peer_ == 0 || state_ != LINK_UP) return;
        const enet_uint32 sent0 = host_->totalSentData;
        const long long freed0 = netq_.freed;
        BundleSealAll();
        enet_host_service(host_, 0, 0);
        // PROBE-START: P199 - what left in the helper's service
        P199Walk();
        // PROBE-END: P199
        SbDrain();
        ++keepPass_.services;
        keepPass_.sentBytes += (long long)(enet_uint32)(host_->totalSentData - sent0);
        keepPass_.ackedPackets += netq_.freed - freed0;
    }
    /* T-1118 (a): the helper ends before this transport does. The flags are set under the lock and the lock is let go
       before the wait, so the helper's last pass can finish; it holds the lock only for one pass.
       Review fold: the wait is bounded (2 s). A memory fault caught by an outer handler while the main thread held the lock
       leaves the lock held for good, and the helper waits on it forever; waiting for the helper without a limit would then
       freeze the main thread at `delete g_link`. When the wait runs out the helper is left where it is and its block is
       kept (keepLeaked_: the lock is never deleted, the event never closed); `on` is already 0 under the lock, so the helper
       never reaches this transport again and the transport and its host can still be freed. Said once per transport. */
    void KeepThreadStop()
    {
        if (keepThread_ == 0) return;
        {
            Guard g(this);
            ::InterlockedExchange(&ks_->quit, 1);
            ::InterlockedExchange(&ks_->on, 0);
            ::SetEvent(ks_->wake);
        }
        const DWORD w = ::WaitForSingleObject(keepThread_, 2000);
        ::CloseHandle(keepThread_); keepThread_ = 0;   /* closing the handle does not end the thread */
        if (w != WAIT_OBJECT_0)
        {
            keepLeaked_ = true;
            ErrorLog("[net] the link helper thread did not end within 2 s (wait result " + N((long long)w) + ") - it is left"
                     " running; its lock and wake event are kept, never freed, and it no longer reaches this link, which closes without it");
            return;
        }
        ::CloseHandle(ks_->wake); ks_->wake = 0;
    }

    // ENet's global init is process-wide and must happen exactly once.
    static bool EnsureEnet(std::string* errOut)
    {
        static int s_state = 0;   // 0 = untried, 1 = ok, -1 = failed
        if (s_state == 1) return true;
        if (s_state == -1)
        {
            if (errOut) *errOut = "enet_initialize previously failed";
            return false;
        }
        if (enet_initialize() != 0)
        {
            s_state = -1;
            if (errOut) *errOut = "enet_initialize failed";
            ErrorLog("[net] enet_initialize FAILED");
            return false;
        }
        s_state = 1;
        DebugLog("[net] ENet initialized");
        return true;
    }

    void Decode(ENetEvent* ev, std::vector<Message>* out)
    {
        const ENetPacket* p = ev->packet;
        bytesIn_ += (unsigned long long)p->dataLength;   /* ByteCounts: every packet ENet delivered, a runt or a bundle included */
        if (p->dataLength < kHeaderBytes)
        {
            ErrorLog("[net] dropped runt packet, len=" + N((long long)p->dataLength));
            return;
        }

        unsigned int declared = 0;
        std::memcpy(&declared, p->data + 1, 4);
        if (declared != p->dataLength - kHeaderBytes)
        {
            // Length disagreement means a truncated or foreign packet - refuse it here
            // rather than let a malformed body reach the replication layer.
            ErrorLog("[net] dropped packet: declared " + N(declared)
                     + " but body is " + N((long long)(p->dataLength - kHeaderBytes)));
            return;
        }

        const unsigned int from = (unsigned int)(size_t)ev->peer->data;
        const Channel lane = (ev->channelID == (enet_uint8)CH_UNRELIABLE) ? CH_UNRELIABLE : CH_RELIABLE;
        /* T-1118 (b): a CHUNK (world-server link only - 88 is no message on the session link) is a piece of a bigger message; the
           pieces are joined here and the whole message is read as if it had come alone (livefirst.h). */
        if (liveDir_ == coopsb::kDirUp && (unsigned int)p->data[0] == livefirst::kMsgChunk && lfHandOn_)
        {
            ++lfChunksIn_;   /* stage 2: the host's bridge hands the world server's pieces on to a Steam joiner unjoined - the joiner joins them */
            DeliverFrame((const char*)p->data, p->dataLength, from, lane, out);
            return;
        }
        if (liveDir_ == coopsb::kDirUp && (unsigned int)p->data[0] == livefirst::kMsgChunk)
        {
            LfChunkIn((const char*)p->data + kHeaderBytes, declared, from, lane, out);
            return;
        }
        DeliverFrame((const char*)p->data, p->dataLength, from, lane, out);
    }
    /* T-1118 (b): one CHUNK's payload into the joiner; a whole message joined goes on as a received frame. A refused piece throws
       away the message being joined (logged: the first 5 and every 100th; counted liveFirst[joinFault]). */
    void LfChunkIn(const char* body, size_t n, unsigned int from, Channel lane, std::vector<Message>* out)
    {
        ++lfChunksIn_;
        std::vector<char> whole;
        const int v = lfJoin_.Feed(body, n, &whole);
        if (v == livefirst::kJoinDup) { ++lfJoinDup_; return; }
        if (livefirst::JoinFault(v))
        {
            ++lfJoinFault_;
            if (coopsbLogThis(lfJoinFault_))
                ErrorLog("[net] a piece of a big message from the world server was refused - " + std::string(livefirst::JoinWord(v))
                         + " (" + N((long long)n) + " bytes; counted liveFirst[joinFault]; the first 5 and every 100th are logged)");
        }
        if (v != livefirst::kJoinDone) return;
        unsigned int type = 0;
        if (!livefirst::FrameOk(whole, &type))
        {
            ++lfJoinFault_;
            if (coopsbLogThis(lfJoinFault_))
                ErrorLog("[net] a big message joined from " + N((long long)whole.size()) + " bytes of pieces has a bad header - dropped (counted liveFirst[joinFault])");
            return;
        }
        ++lfJoinedIn_;
        if (coopsbLogThis(lfJoinedIn_))
            DebugLog("[net] a " + N((long long)whole.size()) + "-byte message (type " + N((long long)type) + ") from the world server was joined from "
                     + N((long long)lfJoin_.LastPieces()) + " pieces (joined message " + N(lfJoinedIn_) + "; the first 5 and every 100th are logged)");
        DeliverFrame(&whole[0], whole.size(), from, lane, out);
    }
    /* One whole frame (its length already checked) to the messages handed up. */
    void DeliverFrame(const char* f, size_t flen, unsigned int from, Channel lane, std::vector<Message>* out)
    {
        unsigned int declared = 0;
        std::memcpy(&declared, f + 1, 4);
        (void)flen;
        /* M13: a BUNDLE (world-server link only - 59 is MSG_TALK on the session link) is unpacked here into its messages, in
           order, so everything above this sees them exactly as if each had come alone. A malformed one is refused whole. */
        if (liveDir_ == coopsb::kDirUp && (unsigned int)(unsigned char)f[0] == coopbundle::kMsgBundle)
        {
            const char* body = f + kHeaderBytes;
            std::vector<coopbundle::Entry> es;
            if (!coopbundle::Decode(body, declared, &es))
            {
                ++bnRecvBad_;
                if (coopsbLogThis(bnRecvBad_))
                    ErrorLog("[net] dropped a malformed bundle of " + N((long long)declared) + " bytes from the world server - none of its messages"
                             " is read (counted bundle[recvBad]; the first 5 and every 100th are logged)");
                return;
            }
            ++bnRecvBundles_; bnRecvBundled_ += (long long)es.size();
            for (size_t i = 0; i < es.size(); ++i)
            {
                Message e;
                e.type = (MsgType)es[i].type;
                e.peer = from;
                e.lane = lane;   /* a bundle's messages arrived on its lane */
                if (es[i].len) e.payload.assign(body + es[i].at, body + es[i].at + es[i].len);
                out->push_back(e);
                ++recv_;
                nettally::CountIn(tallyLink_, es[i].type, kHeaderBytes + es[i].len);   /* each message of a bundle, as if it came alone */
                if (es[i].type == nettally::kTypeLive) nettally::CountLiveIn(tallyLink_, true, body + es[i].at, es[i].len);
            }
            return;
        }
        Message m;
        m.type = (MsgType)(unsigned char)f[0];
        m.peer = from;
        m.lane = lane;
        if (declared)
            m.payload.assign(f + kHeaderBytes, f + kHeaderBytes + declared);
        out->push_back(m);
        ++recv_;
        nettally::CountIn(tallyLink_, (unsigned int)(unsigned char)f[0], kHeaderBytes + (size_t)declared);
        if (liveDir_ == coopsb::kDirUp && (unsigned int)(unsigned char)f[0] == nettally::kTypeLive)   /* 53 is a LIVE envelope on a link to the world server only */
            nettally::CountLiveIn(tallyLink_, true, f + kHeaderBytes, (size_t)declared);
    }

    ENetHost* host_;
    ENetPeer* peer_;
    LinkState state_;
    unsigned long long sent_;
    unsigned long long recv_;
    unsigned int nextPeerId_;
    bool hosting_;      // decides peer-id assignment: host is always 0
    unsigned int connectGen_;   /* P7v: CONNECT + DISCONNECT edges seen, monotonic, process-local */
    unsigned int tLimit_, tMinMs_, tMaxMs_;   /* link1: enet_peer_timeout terms for each CONNECTED peer; all 0 = never called */
    coopsb::Outbox box_;   /* M16: what waits to be handed to ENet, in order */
    SbNetQ netq_;          /* M16: what ENet still holds for this link (its packet free callback keeps it) */
    long long sbDirect_, sbWaited_, sbCoalesced_, sbEpisodes_, sbDropped_, sbSendFailed_, sbWaitMax_;
    int liveDir_;   /* M16 fold 2: coopsb::kDirUp on the world-server link (SetStoreLink), kDirNoLive on the session link */
    int tallyLink_; /* nettally::kLink*: the [NET] TRAFFIC REPORT line this link is counted on (SetStoreLink, SetTrafficLink) */
    bool bundle_;                  /* M13: bundling is on for the connection up now (SetBundling) */
    coopbundle::Collector col_;    /* M13: the open bundle of each lane */
    coopbundle::Tally bnTally_;    /* M13: what the collector did */
    long long bnSendFailed_, bnRecvBundles_, bnRecvBundled_, bnRecvBad_, bnLinksOn_;
    long long udpPackets_, udpBytes_;   /* M13: ENet's datagram counters, harvested (UdpHarvest) */
    unsigned long long bytesOut_, bytesIn_;   /* ByteCounts */
    /* T-1118 (a): the helper that keeps the link serviced during a save (KeepServiced), and the block holding the link's lock */
    HANDLE keepThread_;
    KeepShared* ks_;      /* the lock, the wake event and the helper's flags (KeepShared); never 0 while the transport lives */
    bool keepLeaked_;     /* KeepThreadStop's wait ran out: ks_ is left allocated, its lock and event untouched */
    mutable linkkeep::Pass keepPass_;   /* what the helper did in the open window; lockWaitMaxUs is written by LockIn (main thread only) */
    /* T-1118 (b): the live-first mode (world-server link): the drain rate, the joiner of the world server's pieces, the counters */
    livefirst::Rate lfRate_;
    livefirst::Rate lfRateSure_;   /* the guaranteed bytes alone - the budget's measure while the line is full */
    livefirst::Pace lfPace_;       /* whether this link's line is full, and what positions may take of it then */
    livefirst::Joiner lfJoin_;
    livefirst::Stats lfStats_;
    long long lfChunksIn_, lfJoinedIn_, lfJoinFault_, lfJoinDup_, lfAheadMaxMs_, lfCutLines_;
    bool lfHandOn_;                 /* T-1118 (b) stage 2: the host's bridge's link - CHUNKs are handed up and sent on, never joined or cut here */
    int  lookupError_;              /* the last Join's failed address look-up (transport.h LookupError), 0 none */
    livefirst::HandOn lfHandOnUp_;  /* the joiner's message whose pieces it is handing on */
    // PROBE-START: P199 - the stamps (under the link's lock), the stamp being handed over now, the packet ENet took last, the last round trip read
    p199::Link p199_;
    int p199Cur_;
    ENetPacket* p199LastPkt_;
    long long p199Rtt_;
    // PROBE-END: P199
};

/* T-1168 TEST-ONLY netthrottle: every listed link set for the mode - the list's lock, then each link's own; the count of live links set */
int NtApplyAll(int mode)
{
    int links = 0;
    ::EnterCriticalSection(&s_ntReg.cs);
    for (size_t i = 0; i < s_ntReg.all.size(); ++i) links += s_ntReg.all[i]->NetThrottleApply(mode);
    ::LeaveCriticalSection(&s_ntReg.cs);
    return links;
}

} // namespace

/* When the current TRAFFIC REPORT window began: the plugin's load, then each report. */
static DWORD s_trafficSince = ::GetTickCount();

/* One [NET] TRAFFIC REPORT line per kind of link that carried a message since the last one: out and in by type (the ten with the
   most bytes), the LIVE envelopes' inner types in, and every type's byte totals - one line per link per minute, so a player's
   bug report carries what the links really moved. MAIN THREAD, every 60 s from TalkReportTick (speech.cpp) while a world runs;
   the first line covers everything since the plugin loaded. */
void TrafficReportTick()
{
    static nettally::Table w;
    const DWORD now = ::GetTickCount();
    const long long secs = (long long)((now - s_trafficSince + 500u) / 1000u);
    s_trafficSince = now;
    for (int link = 0; link < nettally::kLinks; ++link)
    {
        nettally::Take(link, &w);
        if (!nettally::Empty(w)) DebugLog(nettally::ReportLine(link, secs, w));
    }
}

/* T-1168 (owner 1425 a) TEST-ONLY, the command verb `netthrottle off|on` (net/transport.h) */
std::string NetThrottleSet(int mode)
{
    if (mode != netthrottle::kOff && mode != netthrottle::kOn) return "error netthrottle usage";
    ::InterlockedExchange(&s_ntOff, mode == netthrottle::kOff ? 1 : 0);   /* first, so a link that connects during the walk below is not missed */
    const int links = NtApplyAll(mode);
    DebugLog(netthrottle::Line("[NET]", mode, links, false));
    return std::string("ok netthrottle ") + netthrottle::Word(mode) + " links=" + netthrottle::Num((unsigned long)links);
}

ITransport* CreateTransport(BackendId which)
{
    switch (which)
    {
    case BACKEND_DIRECT:
        return new EnetTransport();
    case BACKEND_STEAM:
        // Deliberately not silently falling back to direct: the player chose Steam, and
        // quietly substituting a different backend would be exactly the kind of hidden
        // behaviour the "no default" amendment exists to prevent.
        return NewSteamTransport();   /* net/steam_transport.cpp; its Host / Join refuse with a reason where Steam is absent */
    default:
        return 0;
    }
}

const char* MsgTypeName(MsgType t)
{
    switch (t)
    {
    case MSG_HELLO:   return "HELLO";
    case MSG_WELCOME: return "WELCOME";
    case MSG_PING:    return "PING";
    case MSG_PONG:    return "PONG";
    case MSG_SPAWN:   return "SPAWN";
    case MSG_TASK:    return "TASK";
    case MSG_MOVE:    return "MOVE";
    case MSG_HIT:     return "HIT";
    case MSG_STATE:   return "STATE";
    case MSG_APPEARANCE: return "APPEARANCE";   /* T-1508: the log name it lacked (printed UNKNOWN) */
    case MSG_CLOTHING: return "CLOTHING";
    case MSG_COMBATMODE: return "COMBATMODE";
    case MSG_DESPAWN: return "DESPAWN";
    case MSG_SWING: return "SWING";
    case MSG_INTENT: return "INTENT";
    case MSG_CONTEXT: return "CONTEXT";
    case MSG_ZONES: return "ZONES";
    case MSG_SECTORMAP: return "SECTORMAP";
    case MSG_XFER: return "XFER";
    case MSG_XFER_ACK: return "XFER_ACK";
    case MSG_UNLOAD: return "UNLOAD";
    case MSG_RECORD: return "RECORD";
    case MSG_STORE_HELLO: return "STORE_HELLO";
    case MSG_STORE_WELCOME: return "STORE_WELCOME";
    case MSG_STORE_AUTH: return "STORE_AUTH";
    case MSG_RELATION: return "RELATION";
    case MSG_RELSYNC: return "RELSYNC";
    case MSG_RECORD_GONE: return "RECORD_GONE";
    case MSG_WORLD_LISTED: return "WORLD_LISTED";
    case MSG_DELETED_BITS: return "DELETED_BITS";
    case MSG_ITEM_MOVE: return "ITEM_MOVE";
    case MSG_ITEM_REQUEST: return "ITEM_REQUEST";
    case MSG_ITEM_CONFIRM: return "ITEM_CONFIRM";
    case MSG_ITEM_PLACED: return "ITEM_PLACED";
    case MSG_ITEM_REVOKE: return "ITEM_REVOKE";
    case MSG_DOOR_STATE: return "DOOR_STATE";
    case MSG_SAY: return "SAY";
    case MSG_STATS: return "STATS";
    case MSG_CRIME: return "CRIME";
    case MSG_BOUNTY: return "BOUNTY";
    case MSG_CARRY_BREAK: return "CARRY_BREAK";
    case MSG_PRISON: return "PRISON";
    case MSG_TREAT: return "TREAT";
    case MSG_BUILD: return "BUILD";
    case MSG_NAME: return "NAME";   /* names1 */
    case MSG_SLAVE: return "SLAVE";   /* slave1 */
    case MSG_PARITY_REQ: return "PARITY_REQ";   /* par1 */
    case MSG_PARITY_BOX: return "PARITY_BOX";   /* par1 */
    case MSG_HIRE: return "HIRE";   /* recruit1 */
    case MSG_TALK: return "TALK";   /* P26 stages 1-3 */
    case MSG_CAPTURE: return "CAPTURE";   /* P11 */
    case MSG_CAPTURE_DONE: return "CAPTURE_DONE";   /* P11 */
    case MSG_CAPTURE_PLACED: return "CAPTURE_PLACED";   /* P11 f3 */
    case MSG_SHOT: return "SHOT";   /* P104 fix */
    case MSG_PEER_SLOT: return "PEER_SLOT";   /* M5b */
    case MSG_EFFECT: return "EFFECT";   /* T-327 */
    case MSG_INSIDE: return "INSIDE";   /* P25 fold 2 */
    case MSG_RELEASE: return "RELEASE";   /* M7a A1 build 2 [a1b2-en0] */
    case MSG_RELEASE_ACK: return "RELEASE_ACK";   /* M7a A1 build 2 */
    case MSG_ROSTER: return "ROSTER";   /* M7a A1 build 1 [a1b1-en0] */
    case MSG_RECEIPT: return "RECEIPT";   /* M7a A1 build 1 */
    case MSG_MOVESTOP: return "MOVESTOP";
    case MSG_NOT_SHOWN: return "NOT_SHOWN";   /* T-354 */
    case MSG_RESEND: return "RESEND";
    case MSG_KEEPER_RESTOCK: return "KEEPER_RESTOCK";   /* T-799 D4 */
    case MSG_MELEE_DECIDED: return "MELEE_DECIDED";
    case MSG_ITEM_HANDOVER: return "ITEM_HANDOVER";   /* T-889 step 2 */
    case MSG_BLOCK_PICK: return "BLOCK_PICK";   /* T-1101 step 5 */
    case MSG_SWING_END: return "SWING_END";
    case MSG_FIGHT_CHOICE: return "FIGHT_CHOICE";   /* T-1101 design (c) */
    case MSG_SHOT_FIRED: return "SHOT_FIRED";
    case MSG_HAND: return "HAND";
    case MSG_BOX_LOCK: return "BOX_LOCK";   /* T-1061 */
    case MSG_RAID_LEND: return "RAID_LEND";   /* T-1122 build */
    case MSG_RAID_END: return "RAID_END";   /* T-1122 redesign (b) */
    case MSG_RESEARCH_BOOK: return "RESEARCH_BOOK";   /* T-1242 */
    case MSG_TAKEN: return "TAKEN";   /* T-1586 */
    case MSG_TAKEN_REFUSED: return "TAKEN_REFUSED";   /* T-1586 variant 2 */
    case MSG_SESSION_CLOSING: return "SESSION_CLOSING";   /* mmo5 */
    case MSG_SQUAD_LEAD: return "SQUAD_LEAD";   /* T-1 B1 restructure */
    /* 58 (KEEPER) retired by protocol 89 - T-1 B3 restructure */
    case MSG_BYE:     return "BYE";
    default:          return "UNKNOWN";
    }
}

const char* LinkStateName(LinkState s)
{
    switch (s)
    {
    case LINK_DOWN:       return "down";
    case LINK_LISTENING:  return "listening";
    case LINK_CONNECTING: return "connecting";
    case LINK_UP:         return "UP";
    case LINK_FAILED:     return "FAILED";
    default:              return "?";
    }
}

} // namespace net
} // namespace coop
