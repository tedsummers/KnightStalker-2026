#include "felicity.h"

#include "fegtb/fegtb.h"
#include "fegtb/fegtbdb.h"

#include <cstring>
#include <iostream>
#include <mutex>
#include <sstream>
#include <string>
#include <vector>

namespace {

struct CoutSilencer {
    std::ostringstream sink;
    std::streambuf    *orig;
    CoutSilencer() : orig(std::cout.rdbuf(sink.rdbuf())) {}
    ~CoutSilencer() { std::cout.rdbuf(orig); }
};

std::mutex        g_fegtb_mtx;
fegtb::EgtbDb    *g_fegtb_db = nullptr;

static int score_to_dtm_plies(int score, int *out_wdl) {
    if (score == EGTB_SCORE_DRAW) {
        *out_wdl = 0;
        return 0;
    }
    if (score > 0 && score <= EGTB_SCORE_MATE) {
        *out_wdl = 1;
        return EGTB_SCORE_MATE - score;
    }
    if (score < 0 && score >= -EGTB_SCORE_MATE) {
        *out_wdl = -1;
        return EGTB_SCORE_MATE + score;
    }
    *out_wdl = 0;
    return -1;
}

static bool is_valid_egtb_score(int score) {
    return score >= -EGTB_SCORE_MATE && score <= EGTB_SCORE_MATE;
}

} // namespace

extern "C" {

bool felicity_available(void) {
    return true;
}

void felicity_free(void) {
    std::lock_guard<std::mutex> lock(g_fegtb_mtx);
    if (g_fegtb_db) {
        g_fegtb_db->closeAll();
        delete g_fegtb_db;
        g_fegtb_db = nullptr;
    }
}

int felicity_init(const char *path) {
    std::lock_guard<std::mutex> lock(g_fegtb_mtx);
    if (g_fegtb_db) {
        g_fegtb_db->closeAll();
        delete g_fegtb_db;
        g_fegtb_db = nullptr;
    }
    if (!path || path[0] == '\0' || std::strcmp(path, "<empty>") == 0) {
        return 0;
    }

    fegtb::egtbVerbose = false;
    CoutSilencer silence;
    auto *db = new fegtb::EgtbDb();
    db->preload(std::string(path), fegtb::EgtbMemMode::tiny, fegtb::EgtbLoadMode::onrequest);
    int n = db->getSize();
    if (n <= 0) {
        db->closeAll();
        delete db;
        return 0;
    }
    g_fegtb_db = db;
    return n;
}

int felicity_num_tables(void) {
    std::lock_guard<std::mutex> lock(g_fegtb_mtx);
    return g_fegtb_db ? g_fegtb_db->getSize() : 0;
}

bool felicity_probe(const char *fen, int halfmove_clock, bool want_pv, FelicityResult *out) {
    if (!out || !fen) return false;
    std::memset(out, 0, sizeof(*out));

    std::lock_guard<std::mutex> lock(g_fegtb_mtx);
    if (!g_fegtb_db || g_fegtb_db->getSize() <= 0) return false;

    std::string fen_str(fen);
    std::vector<banksia::MoveFull> move_list;
    int score = g_fegtb_db->probe(fen_str, move_list);
    if (!is_valid_egtb_score(score)) {
        return false;
    }

    int wdl = 0;
    int dtm_plies = score_to_dtm_plies(score, &wdl);
    if (dtm_plies < 0) return false;

    out->valid      = true;
    out->wdl        = wdl;
    out->dtm_plies  = dtm_plies;
    out->dtm_moves  = (dtm_plies + 1) / 2;
    out->fifty_safe = (wdl == 0) || (halfmove_clock + dtm_plies <= 100);

    /* Find best move from move_list (move.score is stored from mover's perspective:
     * higher positive = faster mate, 0 = draw, closer to 0 negative = slower loss;
     * note probe() sets move.score = -child_score, so we pick the move with score matching bestScore
     * using Felicity's exact score ordering via EgtbFile::isSmallerScore). */
    int best_idx = -1;
    int best_sc  = EGTB_SCORE_UNSET;
    for (size_t i = 0; i < move_list.size(); i++) {
        int msc = move_list[i].score;
        if (!is_valid_egtb_score(msc)) continue;
        /* Revert child-negated score to parent-perspective DTM score */
        int adj = msc;
        if (adj > 0) adj -= 1;
        else if (adj < 0) adj += 1;
        if (best_idx < 0 || fegtb::EgtbFile::isSmallerScore(best_sc, adj)) {
            best_sc  = adj;
            best_idx = (int)i;
        }
    }
    if (best_idx >= 0) {
        std::string ms = banksia::ChessBoard::moveString_coordinate(move_list[(size_t)best_idx]);
        std::strncpy(out->best_move, ms.c_str(), sizeof(out->best_move) - 1);
        out->best_move[sizeof(out->best_move) - 1] = '\0';
    }

    if (want_pv) {
        CoutSilencer silence;
        auto line = g_fegtb_db->getBestLine(fen_str);
        size_t pos = 0;
        int cnt = 0;
        for (const auto &mv : line.second) {
            std::string ms = banksia::ChessBoard::moveString_coordinate(mv);
            if (ms.empty()) continue;
            if (cnt == 0 && out->best_move[0] == '\0') {
                std::strncpy(out->best_move, ms.c_str(), sizeof(out->best_move) - 1);
            }
            size_t need = ms.size() + (cnt > 0 ? 1 : 0);
            if (pos + need + 1 >= sizeof(out->pv)) break;
            if (cnt > 0) out->pv[pos++] = ' ';
            std::memcpy(out->pv + pos, ms.c_str(), ms.size());
            pos += ms.size();
            cnt++;
        }
        out->pv[pos] = '\0';
        out->pv_len  = cnt;
    }

    return true;
}

} // extern "C"
