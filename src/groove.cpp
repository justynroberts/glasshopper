// MIT License - Copyright (c) fintonlabs.com
#include "groove.h"

#include <string.h>

namespace groove {
namespace {

const char *const kGroupNames[kGroups] = {"basic", "keys", "dance", "gate", "latin", "funk", "riffs", "bass"};

const Rhythm kTable[kGroups][kPerGroup] = {
    {   // basic
        {"whole", "X---------------", false},
        {"halves", "X-------X-------", false},
        {"quarters", "X---x---x---x---", false},
        {"eighths", "X-x-x-x-X-x-x-x-", false},
        {"sixteenths", "XoxoxoxoXoxoxoxo", false},
        {"offbeats", "..x-..x-..x-..x-", false},
        {"dotted", "X--x--x--x--x-x-", false},
        {"gallop", "X-xxX-xxX-xxX-xx", false},
        {"canter", "XxX-XxX-XxX-XxX-", false},
        {"triplets", "XxxXxxXxxXxx", true},
        {"shuffle", "X-xX-xX-xX-x", true},
        {"waltz", "X---x---x---", false},
    },
    {   // keys: comping
        {"ballad", "X-------x---x-x-", false},
        {"anthem", "X--x--x-X--x--x-", false},
        {"push", "X-----X---------", false},
        {"late push", "X-----------x-X-", false},
        {"pop", "X--x--x---x-x---", false},
        {"soul", "X--x----..x-x---", false},
        {"gospel", "X-x--x--X-x--x--", false},
        {"charleston", "X--...X-........", false},
        {"jazz comp", "...x--x.....x--x", false},
        {"heartbeat", "X-x-....X-x-....", false},
        {"answer", "X---....x-x-x-..", false},
        {"slow roll", "X-----x-X-----xx", false},
    },
    {   // dance
        {"house", "X..x..X..x..X.x.", false},
        {"piano house", "X-.x-.x-.x-.x-x-", false},
        {"deep", "...X......X.....", false},
        {"garage", "..X..x....X..x.x", false},
        {"disco", "..X...X...X...Xx", false},
        {"rave", "X.xX.xX.X.xX.xX.", false},
        {"stabs", "X.....x...X.....", false},
        {"techno", "..x..x..x..x..x.", false},
        {"dub chord", "..X-............", false},
        {"electro", "X..X..X.x.X...x.", false},
        {"big room", "X-x-x-xxX-x-xxxx", false},
        {"future", "X--x--x--x--X-X-", false},
    },
    {   // gate
        {"trance", "X.xxX.xxX.xxX.xx", false},
        {"trance 2", "XxX.XxX.XxX.XX.X", false},
        {"stutter", "XXXX....XXXX....", false},
        {"chop", "XX.XX.XX.XX.XX.X", false},
        {"morse", "X.X.XX-.X.XX-.X.", false},
        {"swell", "ooooxxxxxxxxXXXX", false},
        {"fade", "XXXXxxxxxxxxoooo", false},
        {"ping", "X...o...X...o...", false},
        {"echo", "X..x..o.........", false},
        {"drops", "X-------X-.X-.XX", false},
        {"broken", "X.x..X.x.X..x.X.", false},
        {"machine", "XoXXoXXoXoXXoXXo", false},
    },
    {   // latin and african timelines
        {"son 3-2", "X..x..x...x.x...", false},
        {"son 2-3", "..x.x...X..x..x.", false},
        {"rumba", "X..x...x..x.x...", false},
        {"bossa", "X..x..x...x..x..", false},
        {"shiko", "X...x.x...x.x...", false},
        {"soukous", "X..x..x...xx....", false},
        {"gahu", "X..x..x...x...x.", false},
        {"tresillo", "X..x..x.", false},
        {"cinquillo", "X.xx.xx.", false},
        {"habanera", "X..xx.x.", false},
        {"dembow", "...x..X....x..X.", false},
        {"bembe", "X.x.xx.x.x.x", true},
    },
    {   // funk, soul, reggae
        {"funk", "X..x..X..x.x....", false},
        {"scratch", "X.ooX.ooX.ooX.oo", false},
        {"clav", "X.xo.xX.ox.xX.x.", false},
        {"on the one", "X.......x..x..x.", false},
        {"backbeat", "....X.......X...", false},
        {"skank", "..X...X...X...X.", false},
        {"bubble", "o.Xoo.Xoo.Xoo.Xo", false},
        {"boom bap", "X......x..X.....", false},
        {"trap", "X.....x..x..x.xx", false},
        {"drill", "X..X..X...X..X.X", false},
        {"afro", "X..x.x..X.x..x..", false},
        {"half time", "X.........x.....", false},
    },
    {   // riffs: each hit names its chord note
        {"climb", "a234a234a234a234", false},
        {"fall", "d321d321d321d321", false},
        {"rolling", "a232a232a232a232", false},
        {"alberti", "a323a323a323a323", false},
        {"stairs", "a21324354657687.", false},
        {"leaps", "a3243546a3243546", false},
        {"top line", "a.4.3.4.a.5.4.3.", false},
        {"skip", "a..3..2.d..3..2.", false},
        {"call", "a-3-d---..3-2-..", false},
        {"chord tag", "*...1.2.*...3.2.", false},
        {"cascade", "h765432176543212", false},
        {"triplet run", "a23d32a23d32", true},
    },
    {   // bass: for single notes or the bottom of a chord
        {"pulse", "a.1.a.1.a.1.a.1.", false},
        {"octaves", "a.3.a.3.a.3.a.3.", false},
        {"rolling 16", ".111.111.111.111", false},
        {"offbeat", "..a...a...a...a.", false},
        {"root fifth", "a---2---a---2---", false},
        {"acid", "a.13.1a..3.1a.31", false},
        {"disco octave", "a.3.a.3.a.3.a.33", false},
        {"dotted run", "a--1--2--1--3-2-", false},
        {"synthwave", "a1a1a1a1a1a13131", false},
        {"funk pop", "a..1..3..1.2.3..", false},
        {"reese", "a-----..a--1----", false},
        {"walk", "a---2---3---2---", false},
    },
};

const uint8_t kRateTicks[kRates] = {96, 48, 32, 24, 16, 12};
const char *const kRateNames[kRates] = {"1/4", "1/8", "1/8T", "1/16", "1/16T", "1/32"};
const char *const kOrderNames[kOrders] = {"chord", "up", "down", "up down", "played", "pedal", "in out", "random"};

const char *slotsOf(const Groove &g) {
  const Rhythm *r = rhythm(g.rhythm);
  return r ? r->slots : "x";  // an arp without a rhythm plays every slot
}

uint8_t fit(int note) {  // too high: the same note in a lower octave
  while (note > 127) note -= 12;
  return uint8_t(note);
}

}  // namespace

const char *groupName(int group) { return kGroupNames[group % kGroups]; }

const Rhythm *rhythm(uint8_t id) {
  if (!id) return nullptr;
  const int group = (id - 1) / 16, index = (id - 1) % 16;
  return group < kGroups && index < kPerGroup ? &kTable[group][index] : nullptr;
}

uint8_t stepRhythm(uint8_t id, int dir) {
  constexpr int kAll = kGroups * kPerGroup + 1;  // and none
  int n = rhythm(id) ? (id - 1) / 16 * kPerGroup + (id - 1) % 16 + 1 : 0;
  n = (n + dir + kAll) % kAll;
  return n ? rhythmId((n - 1) / kPerGroup, (n - 1) % kPerGroup) : 0;
}

const char *orderName(uint8_t order) { return kOrderNames[order % kOrders]; }

int rateIndex(const Groove &g) { return g.rate && g.rate <= kRates ? g.rate - 1 : 3; }
void setRateIndex(Groove &g, int i) { g.rate = uint8_t((i < 0 ? 0 : (i >= kRates ? kRates - 1 : i)) + 1); }
int slotTicks(const Groove &g) { return kRateTicks[rateIndex(g)]; }
bool tripletRate(int i) { return i == 2 || i == 4; }
const char *rateName(int i) { return kRateNames[i % kRates]; }
int gateIndex(const Groove &g) { return g.gate && g.gate <= kGateSteps ? g.gate : 15; }
int octaves(const Groove &g) { return (g.octaves & 3) + 1; }

bool active(const Groove &g, TrackType t) {
  return t != TrackType::Drum && (rhythm(g.rhythm) || g.order % kOrders != Chord);
}

void pickRhythm(Groove &g, uint8_t id) {
  g.rhythm = id;
  const Rhythm *r = rhythm(id);
  if (r && r->triplet != tripletRate(rateIndex(g))) setRateIndex(g, r->triplet ? 2 : 3);
}

int slotCount(const Groove &g) { return int(strlen(slotsOf(g))); }

Slot slotAt(const Groove &g, uint32_t k, bool enter) {
  const char *s = slotsOf(g);
  const uint32_t len = strlen(s);
  k %= len;
  uint32_t from = k;
  while (enter && from > 0 && s[from] == '-') --from;
  const char c = s[from];
  Slot out{Slot::Rest, 0, 0, 0};
  if (c == '.' || c == '-') return out;
  if (c >= '1' && c <= '8') out.kind = Slot::One, out.index = uint8_t(c - '1');
  else if (c >= 'a' && c <= 'h') out.kind = Slot::One, out.index = uint8_t(c - 'a'), out.accent = 1;
  else if (c == '+') out.kind = Slot::All;
  else if (c == '*') out.kind = Slot::All, out.accent = 1;
  else out.kind = Slot::Next, out.accent = c == 'X' ? 1 : (c == 'o' ? -1 : 0);
  while (k + 1 + out.ties < len && s[k + 1 + out.ties] == '-') out.ties++;
  return out;
}

uint8_t velocity(uint8_t vel, int accent) {
  const int v = accent > 0 ? vel * 5 / 4 : (accent < 0 ? vel * 3 / 5 : vel);
  return uint8_t(v < 1 ? 1 : (v > 127 ? 127 : v));
}

int pick(const Groove &g, const Slot &s, const uint8_t *chord, int count, uint32_t hit, uint32_t pass, uint32_t random,
         uint8_t keyRoot, uint8_t scale, uint8_t out[kVoices]) {
  if (s.kind == Slot::Rest || count < 1) return 0;
  if (count > kVoices) count = kVoices;
  const int oct = octaves(g);
  uint8_t low[kVoices];  // lowest first
  for (int i = 0; i < count; ++i) {
    int k = i;
    for (; k > 0 && low[k - 1] > chord[i]; --k) low[k] = low[k - 1];
    low[k] = chord[i];
  }
  const int order = g.order % kOrders;
  if (s.kind == Slot::All || (s.kind == Slot::Next && order == Chord)) {
    const int up = 12 * int(pass % oct);
    for (int i = 0; i < count; ++i) out[i] = fit(low[i] + up);
    return count;
  }
  if (s.kind == Slot::One) {
    const int up = 12 * int(pass % oct);
    if (count == 1) {  // a single note: itself and its fifth, kept in the key
      int fifth = low[0] + 7;
      while (scale && fifth > low[0] && !inScale(fifth, keyRoot, scale)) --fifth;
      if (fifth > 127) fifth -= 12;
      const uint8_t two[2] = {low[0], uint8_t(fifth)};
      out[0] = fit(two[s.index % 2] + 12 * (s.index / 2) + up);
    } else {
      out[0] = fit(low[s.index % count] + 12 * (s.index / count) + up);
    }
    return 1;
  }
  const int n = count * oct;
  auto at = [&](const uint8_t *from, int i) { return fit(from[i % count] + 12 * (i / count)); };
  switch (order) {
    case Down: out[0] = at(low, n - 1 - int(hit % n)); break;
    case UpDown: {  // the ends are not repeated
      const int cycle = n > 1 ? 2 * n - 2 : 1, i = int(hit % cycle);
      out[0] = at(low, i < n ? i : cycle - i);
      break;
    }
    case Played: out[0] = at(chord, int(hit % n)); break;
    case Pedal:  // the lowest note between each of the others
      if (n == 1 || hit % 2 == 0) out[0] = low[0];
      else out[0] = at(low, 1 + int(hit / 2 % (n - 1)));
      break;
    case InOut: {  // lowest, highest, second lowest, second highest...
      const int i = int(hit % n);
      out[0] = at(low, i % 2 ? n - 1 - i / 2 : i / 2);
      break;
    }
    case Random: out[0] = at(low, int(random % n)); break;
    default: out[0] = at(low, int(hit % n)); break;  // Up
  }
  return 1;
}

uint32_t slotStart(const Groove &g, uint32_t k, uint32_t stepTicks, uint32_t swingTicks) {
  const uint32_t t = k * slotTicks(g);
  if (!swingTicks || tripletRate(rateIndex(g))) return t;
  const uint32_t pair = 2 * stepTicks, in = t % pair, start = t - in, middle = stepTicks + swingTicks;
  if (in <= stepTicks) return start + in * middle / stepTicks;
  return start + middle + (in - stepTicks) * (pair - middle) / stepTicks;
}

}  // namespace groove
