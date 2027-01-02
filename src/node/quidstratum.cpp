// Copyright (c) 2026 The Quidcoin developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

// Quidcoin built-in Stratum (v1) server for SHA-256d miners such as a Bitaxe (-stratum=<port>).
// Works from the block-3000 update on (dual mining). Solo mining only: every block found pays
// the address given as the miner's user name (or the node's -stratumaddress / -mine addresses).
// Shares are only used to show the miner is working; there is no pool accounting.

#include <node/quidstratum.h>

#include <chain.h>
#include <consensus/merkle.h>
#include <consensus/powalgo.h>
#include <hash.h>
#include <interfaces/mining.h>
#include <key_io.h>
#include <logging.h>
#include <netbase.h>
#include <node/context.h>
#include <node/mining_types.h>
#include <primitives/block.h>
#include <primitives/transaction.h>
#include <streams.h>
#include <sync.h>
#include <univalue.h>
#include <util/sock.h>
#include <util/strencodings.h>
#include <util/thread.h>
#include <util/threadinterrupt.h>
#include <util/time.h>
#include <validation.h>

#include <arith_uint256.h>

#include <atomic>
#include <chrono>
#include <list>
#include <map>
#include <memory>
#include <mutex>
#include <thread>

namespace node {
namespace {
constexpr uint32_t VERSION_ROLLING_MASK{0x1fffe000};
constexpr int MAX_CLIENTS{64};

CThreadInterrupt g_interrupt;
std::thread g_listen_thread;
std::mutex g_threads_mutex;
struct ClientThread {
    std::thread thread;
    std::shared_ptr<std::atomic<bool>> done;
};
std::list<ClientThread> g_client_threads;
std::atomic<int> g_clients{0};
std::atomic<uint32_t> g_extranonce_counter{1};

struct Job {
    std::string id;
    CBlock block;            //!< template; coinbase scriptSig has 8 placeholder bytes
    std::string coinb1, coinb2;
    std::vector<uint256> branch;
    int height{0};
};

std::string Hex32BE(uint32_t v) { return strprintf("%08x", v); }

std::string StratumPrevHash(const uint256& h)
{
    // Stratum sends the previous block hash as 8 words, each word byte-swapped.
    std::vector<unsigned char> out(h.begin(), h.end());
    for (size_t i = 0; i < 32; i += 4) std::reverse(out.begin() + i, out.begin() + i + 4);
    return HexStr(out);
}

arith_uint256 ShareTarget(double diff)
{
    // Difficulty 1 = 0x00000000ffff0000... (Bitcoin pool difficulty).
    arith_uint256 diff1;
    diff1.SetCompact(0x1d00ffff);
    if (diff <= 0) diff = 1;
    const uint64_t scaled{uint64_t(diff * 1024.0)};
    return (diff1 / std::max<uint64_t>(scaled, 1)) * 1024;
}

class Client
{
public:
    Client(NodeContext& node, std::unique_ptr<Sock> sock, std::vector<CScript> payouts, double diff)
        : m_node{node}, m_sock{std::move(sock)}, m_payouts{std::move(payouts)}, m_diff{diff},
          m_extranonce1{g_extranonce_counter.fetch_add(1)} {}

    void Run()
    {
        LogInfo("Stratum: miner connected");
        auto last_job{NodeClock::now()};
        uint256 last_tip;
        while (!g_interrupt) {
            // Read one line if there is one (short wait), else check for a new block.
            Sock::Event ev{0};
            if (!m_sock->Wait(std::chrono::milliseconds{500}, Sock::RecvEvent, &ev)) break;
            if (ev & Sock::RecvEvent) {
                std::string line;
                try {
                    line = m_sock->RecvUntilTerminator('\n', std::chrono::seconds{10}, g_interrupt, 16 * 1024);
                } catch (const std::exception&) {
                    break;
                }
                if (!Handle(line)) break;
            }
            if (m_authorized) {
                const uint256 tip{WITH_LOCK(cs_main, return m_node.chainman->ActiveChain().Tip()->GetBlockHash())};
                const bool stale{NodeClock::now() - last_job > std::chrono::seconds{30}};
                if (tip != last_tip || stale) {
                    if (SendJob(tip != last_tip)) {
                        last_tip = tip;
                        last_job = NodeClock::now();
                    } else {
                        last_job = NodeClock::now(); // not yet (before the update): try again later
                        last_tip = tip;
                    }
                }
            }
        }
        LogInfo("Stratum: miner disconnected (%u shares, %u blocks)", m_shares, m_blocks);
    }

private:
    NodeContext& m_node;
    std::unique_ptr<Sock> m_sock;
    std::vector<CScript> m_payouts;
    double m_diff;
    uint32_t m_extranonce1;
    bool m_authorized{false};
    bool m_version_rolling{false};
    std::optional<CScript> m_worker_payout;
    std::map<std::string, Job> m_jobs;
    uint64_t m_job_counter{0};
    uint64_t m_shares{0}, m_blocks{0};

    void Send(const UniValue& v)
    {
        std::string s{v.write() + "\n"};
        m_sock->SendComplete(std::span<const char>{s.data(), s.size()}, std::chrono::seconds{10}, g_interrupt);
    }
    void Reply(const UniValue& id, const UniValue& result, const UniValue& error = NullUniValue)
    {
        UniValue r(UniValue::VOBJ);
        r.pushKV("id", id);
        r.pushKV("result", result);
        r.pushKV("error", error);
        Send(r);
    }
    void Notify(const std::string& method, const UniValue& params)
    {
        UniValue r(UniValue::VOBJ);
        r.pushKV("id", NullUniValue);
        r.pushKV("method", method);
        r.pushKV("params", params);
        Send(r);
    }
    static UniValue Err(int code, const std::string& msg)
    {
        UniValue e(UniValue::VARR);
        e.push_back(code);
        e.push_back(msg);
        e.push_back(NullUniValue);
        return e;
    }

    bool Handle(const std::string& line)
    {
        UniValue req;
        if (!req.read(line) || !req.isObject()) return true; // ignore junk
        const UniValue& id{req.find_value("id")};
        const std::string method{req.find_value("method").isStr() ? req.find_value("method").get_str() : ""};
        const UniValue& params{req.find_value("params")};
        try {
            if (method == "mining.subscribe") {
                UniValue subs(UniValue::VARR), s1(UniValue::VARR), s2(UniValue::VARR);
                s1.push_back("mining.set_difficulty"); s1.push_back(strprintf("%08x", m_extranonce1));
                s2.push_back("mining.notify"); s2.push_back(strprintf("%08x", m_extranonce1));
                subs.push_back(s1); subs.push_back(s2);
                UniValue res(UniValue::VARR);
                res.push_back(subs);
                res.push_back(strprintf("%08x", m_extranonce1));
                res.push_back(4); // extranonce2 size
                Reply(id, res);
            } else if (method == "mining.configure") {
                UniValue res(UniValue::VOBJ);
                if (params.isArray() && params.size() >= 1 && params[0].isArray()) {
                    for (const UniValue& ext : params[0].getValues()) {
                        if (ext.isStr() && ext.get_str() == "version-rolling") {
                            m_version_rolling = true;
                            res.pushKV("version-rolling", true);
                            res.pushKV("version-rolling.mask", Hex32BE(VERSION_ROLLING_MASK));
                        }
                    }
                }
                Reply(id, res);
            } else if (method == "mining.authorize") {
                // User name = a Quidcoin address (optionally "address.worker"): blocks found pay that address.
                std::string user{params.isArray() && params.size() >= 1 && params[0].isStr() ? params[0].get_str() : ""};
                if (const auto dot{user.find('.')}; dot != std::string::npos) user = user.substr(0, dot);
                const CTxDestination dest{DecodeDestination(user)};
                if (IsValidDestination(dest)) {
                    m_worker_payout = GetScriptForDestination(dest);
                } else if (m_payouts.empty()) {
                    Reply(id, false, Err(24, "Use your Quidcoin address (qd1...) as the user name"));
                    return true;
                }
                m_authorized = true;
                Reply(id, true);
                UniValue d(UniValue::VARR);
                d.push_back(m_diff);
                Notify("mining.set_difficulty", d);
            } else if (method == "mining.submit") {
                Reply(id, Submit(params));
            } else if (method == "mining.suggest_difficulty" || method == "mining.extranonce.subscribe") {
                Reply(id, true);
            } else if (!method.empty()) {
                Reply(id, NullUniValue, Err(20, "Unknown method"));
            }
        } catch (const std::exception& e) {
            LogInfo("Stratum: %s", e.what());
            return false;
        }
        return true;
    }

    bool SendJob(bool clean)
    {
        ChainstateManager& chainman{*m_node.chainman};
        const int next_height{WITH_LOCK(cs_main, return chainman.ActiveChain().Height()) + 1};
        if (next_height < chainman.GetConsensus().nQuidForkHeight) {
            static std::atomic<bool> logged{false};
            if (!logged.exchange(true)) LogInfo("Stratum: SHA-256d mining starts at block %d; waiting", chainman.GetConsensus().nQuidForkHeight);
            return false;
        }
        {
            // block-5555 update: at most 3 SHA-256 blocks in a row (unless RandomX has been silent for 2 hours).
            LOCK(cs_main);
            const CBlockIndex* tip{chainman.ActiveChain().Tip()};
            if (next_height >= chainman.GetConsensus().nQuid4444Height &&
                !QuidShaStreakAllowed(tip, std::max<int64_t>(GetTime(), tip->GetMedianTimePast() + 1), chainman.GetConsensus())) {
                static std::atomic<int> last_logged{0};
                if (last_logged.exchange(next_height) != next_height) LogInfo("Stratum: 3 SHA-256 blocks in a row; waiting for a RandomX block (block %d)", next_height);
                return false;
            }
        }
        const CScript payout{m_worker_payout ? *m_worker_payout : m_payouts[size_t(next_height - 1) % m_payouts.size()]};
        BlockCreateOptions opts{.sha256d = true, .coinbase_output_script = payout};
        std::unique_ptr<interfaces::BlockTemplate> tmpl{m_node.mining->createNewBlock(opts, /*cooldown=*/false)};
        if (!tmpl) return false;
        Job job;
        job.block = tmpl->getBlock();
        job.height = next_height;
        // Coinbase: scriptSig = template prefix (height) || push of 8 bytes (extranonce1 + extranonce2).
        CMutableTransaction cb{*job.block.vtx[0]};
        CScript sig{cb.vin[0].scriptSig};
        const size_t prefix_len{sig.size()};
        sig.insert(sig.end(), 0x08);
        sig.insert(sig.end(), 8, 0x00);
        cb.vin[0].scriptSig = sig;
        job.block.vtx[0] = MakeTransactionRef(cb);
        DataStream ss;
        ss << TX_NO_WITNESS(CTransaction{cb});
        const std::vector<unsigned char> bytes{UCharCast(ss.data()), UCharCast(ss.data()) + ss.size()};
        // version(4) + vin count(1) + prevout(36) + scriptSig length (compact size) + prefix + push byte
        const size_t len_size{GetSizeOfCompactSize(sig.size())};
        const size_t en_pos{4 + 1 + 36 + len_size + prefix_len + 1};
        job.coinb1 = HexStr(std::span{bytes}.first(en_pos));
        job.coinb2 = HexStr(std::span{bytes}.subspan(en_pos + 8));
        job.branch = TransactionMerklePath(job.block, 0);
        job.id = strprintf("%x", ++m_job_counter);
        if (clean) m_jobs.clear();
        while (m_jobs.size() >= 8) m_jobs.erase(m_jobs.begin());
        UniValue p(UniValue::VARR);
        p.push_back(job.id);
        p.push_back(StratumPrevHash(job.block.hashPrevBlock));
        p.push_back(job.coinb1);
        p.push_back(job.coinb2);
        UniValue br(UniValue::VARR);
        for (const uint256& h : job.branch) br.push_back(HexStr(h));
        p.push_back(br);
        p.push_back(Hex32BE(uint32_t(job.block.nVersion)));
        p.push_back(Hex32BE(job.block.nBits));
        p.push_back(Hex32BE(job.block.nTime));
        p.push_back(clean);
        m_jobs.emplace(job.id, std::move(job));
        Notify("mining.notify", p);
        return true;
    }

    UniValue Submit(const UniValue& params)
    {
        if (!m_authorized) return false;
        if (!params.isArray() || params.size() < 5) return false;
        auto it{m_jobs.find(params[1].get_str())};
        if (it == m_jobs.end()) return false; // stale job
        const Job& job{it->second};
        const std::string en2{params[2].get_str()};
        if (en2.size() != 8 || !IsHex(en2)) return false;
        const auto ntime{ToIntegral<uint32_t>(params[3].get_str(), 16)};
        const auto nonce{ToIntegral<uint32_t>(params[4].get_str(), 16)};
        if (!ntime || !nonce) return false;
        CBlock block{job.block};
        // Coinbase with this miner's extranonces.
        CMutableTransaction cb{*block.vtx[0]};
        std::vector<unsigned char> en{ParseHex(strprintf("%08x", m_extranonce1))};
        const std::vector<unsigned char> en2b{ParseHex(en2)};
        en.insert(en.end(), en2b.begin(), en2b.end());
        CScript& sig{cb.vin[0].scriptSig};
        std::copy(en.begin(), en.end(), sig.end() - 8);
        block.vtx[0] = MakeTransactionRef(cb);
        block.hashMerkleRoot = BlockMerkleRoot(block);
        block.nTime = *ntime;
        block.nNonce = *nonce;
        if (params.size() >= 6 && params[5].isStr() && m_version_rolling) {
            const auto bits{ToIntegral<uint32_t>(params[5].get_str(), 16)};
            if (!bits || (*bits & ~VERSION_ROLLING_MASK)) return false;
            block.nVersion = int32_t((uint32_t(block.nVersion) & ~VERSION_ROLLING_MASK) | *bits);
        }
        const uint256 hash{block.GetHash()};
        const arith_uint256 h{UintToArith256(hash)};
        arith_uint256 target;
        target.SetCompact(block.nBits);
        if (h > ShareTarget(m_diff) && h > target) {
            DataStream hs; hs << static_cast<const CBlockHeader&>(block);
            LogDebug(BCLog::NET, "Stratum: share above target: %s (job %s, header %s)\n", hash.ToString(), job.id, HexStr(hs));
            return false; // below share difficulty
        }
        ++m_shares;
        if (h <= target) {
            auto shared{std::make_shared<const CBlock>(block)};
            bool new_block{false};
            const bool ok{m_node.chainman->ProcessNewBlock(shared, /*force_processing=*/true, /*min_pow_checked=*/true, &new_block)};
            if (ok && new_block) {
                ++m_blocks;
                LogInfo("Stratum: SHA-256d miner FOUND BLOCK %s at height %d", hash.ToString(), job.height);
            } else {
                LogInfo("Stratum: block %s from miner was not accepted", hash.ToString());
            }
        }
        return true;
    }
};

void ListenLoop(NodeContext& node, std::shared_ptr<Sock> listen, std::vector<CScript> payouts, double diff)
{
    while (!g_interrupt) {
        Sock::Event ev{0};
        if (!listen->Wait(std::chrono::milliseconds{500}, Sock::RecvEvent, &ev)) continue;
        if (!(ev & Sock::RecvEvent)) continue;
        sockaddr_storage addr;
        socklen_t len{sizeof(addr)};
        std::unique_ptr<Sock> s{listen->Accept(reinterpret_cast<sockaddr*>(&addr), &len)};
        if (!s) continue;
        if (g_clients >= MAX_CLIENTS) continue; // closes it
        ++g_clients;
        std::lock_guard<std::mutex> lock(g_threads_mutex);
        // Free the threads of miners that have disconnected.
        std::erase_if(g_client_threads, [](ClientThread& c) {
            if (!*c.done) return false;
            c.thread.join();
            return true;
        });
        auto done{std::make_shared<std::atomic<bool>>(false)};
        std::thread client;
        try {
            client = std::thread([&node, done, sock = std::move(s), payouts, diff]() mutable {
            try {
                Client c{node, std::move(sock), payouts, diff};
                c.Run();
            } catch (const std::exception& e) {
                LogInfo("Stratum: %s", e.what());
            }
            --g_clients;
            *done = true;
            });
        } catch (const std::system_error& e) { // no thread to spare: turn this miner away, keep the node running
            --g_clients;
            LogWarning("Stratum: cannot serve another miner now (%s)", e.what());
            continue;
        }
        g_client_threads.push_back({std::move(client), std::move(done)});
    }
}
} // namespace

bool StartQuidStratum(NodeContext& node, const std::string& bind, uint16_t port, const std::vector<CScript>& payouts, double diff, std::string& error)
{
    const CService addr{LookupNumeric(bind, port)};
    if (!addr.IsValid() && !addr.IsBindAny()) { error = "invalid -stratumbind address"; return false; } // 0.0.0.0 (all addresses) is allowed
    sockaddr_storage storage;
    socklen_t len{sizeof(storage)};
    if (!addr.GetSockAddr(reinterpret_cast<sockaddr*>(&storage), &len)) { error = "invalid -stratumbind address"; return false; }
    std::unique_ptr<Sock> sock{CreateSock(storage.ss_family, SOCK_STREAM, IPPROTO_TCP)};
    if (!sock) { error = "cannot create socket"; return false; }
    int one{1};
    (void)sock->SetSockOpt(SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
    if (sock->Bind(reinterpret_cast<sockaddr*>(&storage), len) != 0) { error = strprintf("cannot bind %s (already in use?)", addr.ToStringAddrPort()); return false; }
    if (sock->Listen(16) != 0) { error = "cannot listen"; return false; }
    g_interrupt.reset();
    LogInfo("Stratum: listening on %s for SHA-256d miners (share difficulty %g)", addr.ToStringAddrPort(), diff);
    g_listen_thread = std::thread(&util::TraceThread, "stratum", [&node, s = std::shared_ptr<Sock>(std::move(sock)), payouts, diff] {
        ListenLoop(node, s, payouts, diff);
    });
    return true;
}

void StopQuidStratum()
{
    g_interrupt();
    if (g_listen_thread.joinable()) g_listen_thread.join();
    std::lock_guard<std::mutex> lock(g_threads_mutex);
    for (auto& c : g_client_threads) if (c.thread.joinable()) c.thread.join();
    g_client_threads.clear();
}
} // namespace node
