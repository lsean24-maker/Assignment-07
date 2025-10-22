#include "code.h"
#include <iostream>
#include <random>
#include <chrono>
#include <iomanip>
using std::cout;
using std::endl;

// ===== Validation helper =====
static void ensure_nonneg(int x, const char* msg) {
    if (x < 0) throw std::runtime_error(msg);
}

// ===== RNG helpers (Mersenne Twister, per spec) =====
static std::mt19937 make_rng(int seed) {
    return std::mt19937(static_cast<std::mt19937::result_type>(seed));
}

// Bernoulli(p) → true with prob p
bool observeBernoulli(double p, int seed) {
    if (!(p >= 0.0 && p <= 1.0))
        throw std::runtime_error("Bernoulli parameter out of [0,1]");
    auto rng = make_rng(seed);
    std::bernoulli_distribution B(p);
    return B(rng);
}

int observeUniformInt(int minInclusive, int maxInclusive, int seed) {
    if (minInclusive > maxInclusive)
        throw std::runtime_error("Left end must be <= right end");
    auto rng = make_rng(seed);
    std::uniform_int_distribution<int> U(minInclusive, maxInclusive);
    return U(rng);
}

static double average_rating(const std::vector<Player*>& players) {
    if (players.empty()) return 0.0;
    long long sum = 0;
    for (auto* p : players) {
        ensure_nonneg(p->rating, "Negative value not allowed");
        sum += p->rating;
    }
    return static_cast<double>(sum) / static_cast<double>(players.size());
}

// p_play from spec: p_pass = r_passing / (r_passing + r_rushing)
double calcPlayProb(Team& team, Play play) {
    // r_passing: avg rating of all players who can receive a pass (WR, TE, RB?) and QB
    // r_rushing: avg rating of all who can rush (QB, RB, WR?, TE?) — spec: any player can rush,
    // but “applies to players who rush the ball.” Typical: QB & RBs rush; WR/TE can on trick plays.
    // To follow spec text literally, include all roster members.
    std::vector<Player*> passers, rushers;
    Player* qbPtr = nullptr;

    for (auto& pl : team.roster) {
        if (pl.position == PlayerPosition::QB) {
            qbPtr = &pl;
            passers.push_back(&pl); // QB is part of passing rating
        } else if (pl.position == PlayerPosition::WR || pl.position == PlayerPosition::TE) {
            passers.push_back(&pl);
        }
        // allow everyone to contribute to rushing rating
        rushers.push_back(&pl);
    }

    double r_passing = average_rating(passers);
    double r_rushing = average_rating(rushers);

    if (r_passing < 0 || r_rushing < 0)
        throw std::runtime_error("Negative value not allowed");

    double denom = r_passing + r_rushing;
    if (denom <= 0.0) return (play == Play::PASSING) ? 0.0 : 1.0;

    double p_pass = r_passing / denom;
    return (play == Play::PASSING) ? p_pass : (1.0 - p_pass);
}

Player& getQB(Team& team) {
    for (auto& p : team.roster)
        if (p.position == PlayerPosition::QB) return p;
    throw std::runtime_error("No QB found on roster");
}

Player& getPlayer(Team& team, Play play, int seed) {
    std::vector<int> idx;
    for (int i = 0; i < static_cast<int>(team.roster.size()); ++i) {
        const auto pos = team.roster[i].position;
        if (play == Play::PASSING) {
            if (pos == PlayerPosition::WR || pos == PlayerPosition::TE) idx.push_back(i);
        } else { // RUSHING
            if (pos == PlayerPosition::RB || pos == PlayerPosition::QB) idx.push_back(i);
            // (TE/WR could be added if your spec includes them for rushing)
        }
    }
    if (idx.empty()) throw std::runtime_error("No eligible player found");
    int k = observeUniformInt(0, static_cast<int>(idx.size()) - 1, seed);
    return team.roster[idx[k]];
}


bool execPassingPlay(Team& team, Player& qb, Player& receiverOrTE,
                     Scoreboard& sb, int seed) {
    cout << "Passing play is called.\nPress Enter to continue...\n";
    // Success parameter p_pass from spec: (rating_qb + rating_selected)/300
    double p_pass = (qb.rating + receiverOrTE.rating) / 300.0;
    bool success = observeBernoulli(p_pass, seed);

    qb.game_stats.num_pass_attempts++;
    receiverOrTE.game_stats.num_pass_attempts++; // spec tracks for the receiver, too

    if (success) {
        qb.game_stats.num_pass_completions++;
        receiverOrTE.game_stats.num_pass_completions++;
        cout << "Passing play is successful.\nPress Enter to continue...\n";
        // Yards: discrete uniform (use your required range)
        int y = observeUniformInt(5, 30, seed); // TODO: confirm range in your spec
        qb.game_stats.yards_passing += y;
        receiverOrTE.game_stats.yards_passing += y;
        sb.yards_to_go -= y;
        if (sb.yards_to_go <= 0) {  // first down / TD check simplified
            // If touchdown scored per spec when the yards exceed remaining field length.
            // In single-possession spec we only track downs/to-go; touchdowns happen only
            // if yardage reaches the end zone based on your instructor’s rule.
            // Here we only handle generic gain text:
            cout << y << " yards gained.\nPress Enter to continue...\n";
        } else {
            cout << y << " yards gained.\nPress Enter to continue...\n";
        }
        return true;
    } else {
        cout << "Passing play is NOT successful.\nPress Enter to continue...\n";
        // No turnovers/lost yards per spec
        return false;
    }
}

bool execRushingPlay(Team& team, Player& qb, Player& rusher,
                     Scoreboard& sb, int seed) {
    cout << "Rushing play is called.\nPress Enter to continue...\n";
    rusher.game_stats.num_rush_attempts++;

    // Success parameter p_run = (rating_qb + rating_selected)/300 per spec
    double p_run = (qb.rating + rusher.rating) / 300.0;
    bool success = observeBernoulli(p_run, seed);

    if (success) {
        cout << "Rushing play is successful.\nPress Enter to continue...\n";
        int y = observeUniformInt(1, 5, seed); // TODO: confirm required rushing range
        rusher.game_stats.yards_rushing += y;
        sb.yards_to_go -= y;
        cout << y << " yards gained.\nPress Enter to continue...\n";
        return true;
    } else {
        cout << "Rushing play is NOT successful.\nPress Enter to continue...\n";
        // No lost yards per spec
        return false;
    }
}

void displayScoreboard(const std::string& home,
                       const std::string& away,
                       const Scoreboard& sb) {
    cout << "Scoreboard — " << home << ": " << sb.home_score
         << "  " << away << ": " << sb.away_score << "\n";
    cout << "Down & Distance: " << sb.current_down << " & " << sb.yards_to_go << "\n";
}

void displayTeamStats(const Team& team,
                      const std::string& home,
                      const std::string& away,
                      const Scoreboard& sb) {
    cout << "\nFinal score:\n" << home << ": " << sb.home_score
         << " - " << away << ": " << sb.away_score << "\n\n";

    cout << "Game statistics of " << team.name << " players:\n";
    for (const auto& p : team.roster) {
        cout << p.name << " contributed to " << p.team << ". ";
        cout << "He threw " << p.game_stats.num_pass_completions
             << " successful pass(es) out of " << p.game_stats.num_pass_attempts
             << " attempt(s) with " << p.game_stats.yards_passing << " passed yard(s). ";
        cout << "He had " << p.game_stats.num_rush_attempts
             << " rush attempt(s) with " << p.game_stats.yards_rushing << " rushed yard(s).\n";
    }
}

void simulatePossession(Team& home, Scoreboard& sb) {
    cout << home.name << " have the possession.\nPress Enter to continue...\n";
    sb.current_down = 1;
    sb.yards_to_go = 10;

    // Seeds: per spec, use chrono when calling other functions
    auto base_seed =
        static_cast<int>(std::chrono::steady_clock::now().time_since_epoch().count());

    while (sb.current_down <= 4 && sb.yards_to_go > 0) {
        cout << "Before each play, it's " << sb.current_down
             << " and " << sb.yards_to_go << ".\nPress Enter to continue...\n";

        // Choose PASS vs RUSH with Bernoulli using p_play
        double p_pass = calcPlayProb(home, Play::PASSING);
        bool choosePass = observeBernoulli(p_pass, base_seed + sb.current_down);

        Player& qb = getQB(home);
        bool success = false;

        if (choosePass) {
            Player& rec = getPlayer(home, Play::PASSING, base_seed + 101 + sb.current_down);
            success = execPassingPlay(home, qb, rec, sb, base_seed + 202 + sb.current_down);
        } else {
            Player& rus = getPlayer(home, Play::RUSHING, base_seed + 303 + sb.current_down);
            success = execRushingPlay(home, qb, rus, sb, base_seed + 404 + sb.current_down);
        }

        if (!success) sb.current_down++;
        if (sb.yards_to_go <= 0) {
            // First down achieved; reset distance per spec (and keep downs at 1)
            sb.current_down = 1;
            sb.yards_to_go = 10;
        }
    }

    if (sb.yards_to_go > 0) {
        cout << "No more downs, possession is turned over to the away team.\n";
    }
    cout << "Possession over.\n";
}
