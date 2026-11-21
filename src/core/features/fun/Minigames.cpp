#include "pch.h"
#include "Minigames.h"
#include "render/Style.h"
#include "render/Widgets.h"
#include "imgui.h"
#include <algorithm>
#include <array>
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <random>
#include <string>
#include <vector>

namespace Minigames {

    namespace {

        constexpr float kPi = 3.14159265358979323846f;

        struct Rect {
            float x = 0.0f;
            float y = 0.0f;
            float w = 0.0f;
            float h = 0.0f;

            float Right() const { return x + w; }
            float Bottom() const { return y + h; }
            float Cx() const { return x + w * 0.5f; }
            float Cy() const { return y + h * 0.5f; }
        };

        static ImU32 Col(int r, int g, int b, int a = 255) {
            return IM_COL32(r, g, b, a);
        }

        static ImU32 Shade(ImU32 c, float factor) {
            const int r = (int)(((c >> IM_COL32_R_SHIFT) & 0xFF) * factor);
            const int g = (int)(((c >> IM_COL32_G_SHIFT) & 0xFF) * factor);
            const int b = (int)(((c >> IM_COL32_B_SHIFT) & 0xFF) * factor);
            const int a = (int)((c >> IM_COL32_A_SHIFT) & 0xFF);
            return IM_COL32(std::clamp(r, 0, 255), std::clamp(g, 0, 255), std::clamp(b, 0, 255), a);
        }

        static float TextWidth(const char* text, float size) {
            ImFont* font = ImGui::GetFont();
            return font->CalcTextSizeA(size, FLT_MAX, 0.0f, text).x;
        }

        static void TextAt(ImDrawList* d, float x, float y, const char* text, ImU32 color, float size = 0.0f) {
            ImFont* font = ImGui::GetFont();
            const float fontSize = size > 0.0f ? size : ImGui::GetFontSize();
            d->AddText(font, fontSize, ImVec2(x, y), color, text);
        }

        static void TextIn(ImDrawList* d, const Rect& r, const char* text, ImU32 color, float size = 0.0f) {
            ImFont* font = ImGui::GetFont();
            const float fontSize = size > 0.0f ? size : ImGui::GetFontSize();
            const ImVec2 ts = font->CalcTextSizeA(fontSize, FLT_MAX, 0.0f, text);
            d->AddText(font, fontSize,
                ImVec2(r.x + (r.w - ts.x) * 0.5f, r.y + (r.h - ts.y) * 0.5f), color, text);
        }

        static void Panel(ImDrawList* d, const Rect& r, float fillAlpha = 10.0f) {
            d->AddRectFilled(ImVec2(r.x, r.y), ImVec2(r.Right(), r.Bottom()),
                Col(255, 255, 255, (int)fillAlpha), 10.0f);
            d->AddRect(ImVec2(r.x, r.y), ImVec2(r.Right(), r.Bottom()),
                Col(255, 255, 255, 26), 10.0f, 0, 1.0f);
        }

        static bool GameButton(ImDrawList* d, const Rect& r, const char* label,
            ImU32 fill, bool enabled, const char* id) {
            ImGui::PushID(id);
            ImGui::SetCursorScreenPos(ImVec2(r.x, r.y));
            ImGui::InvisibleButton("##game_button", ImVec2(r.w, r.h));
            const bool hovered = ImGui::IsItemHovered();
            const bool clicked = ImGui::IsItemClicked();
            ImGui::PopID();

            const ImU32 base = enabled ? (hovered ? Shade(fill, 1.32f) : fill) : Shade(fill, 0.55f);
            d->AddRectFilled(ImVec2(r.x, r.y), ImVec2(r.Right(), r.Bottom()), base, 6.0f);
            d->AddRect(ImVec2(r.x, r.y), ImVec2(r.Right(), r.Bottom()),
                Col(255, 255, 255, enabled ? (hovered ? 74 : 36) : 16), 6.0f, 0, 1.0f);
            TextIn(d, r, label, enabled ? Col(244, 245, 250) : Col(150, 150, 162, 170));
            return enabled && clicked;
        }

        struct Card {
            int rank = 0;
            int suit = 0;
        };

        static std::mt19937& Rng() {
            static std::mt19937 engine{ std::random_device{}() };
            return engine;
        }

        static const char* RankLabel(int rank) {
            switch (rank) {
            case 14: return "A";
            case 13: return "K";
            case 12: return "Q";
            case 11: return "J";
            case 10: return "10";
            case 9: return "9";
            case 8: return "8";
            case 7: return "7";
            case 6: return "6";
            case 5: return "5";
            case 4: return "4";
            case 3: return "3";
            case 2: return "2";
            default: return "";
            }
        }

        static void FillDeck(std::vector<Card>& deck) {
            deck.clear();
            deck.reserve(52);
            for (int s = 0; s < 4; ++s) {
                for (int r = 2; r <= 14; ++r) {
                    deck.push_back(Card{ r, s });
                }
            }
            std::shuffle(deck.begin(), deck.end(), Rng());
        }

        static void DrawSuit(ImDrawList* d, float cx, float cy, float s, int suit, ImU32 color) {
            switch (suit) {
            case 0: {
                d->AddTriangleFilled(
                    ImVec2(cx, cy - s * 0.56f),
                    ImVec2(cx + s * 0.46f, cy + s * 0.14f),
                    ImVec2(cx - s * 0.46f, cy + s * 0.14f), color);
                d->AddCircleFilled(ImVec2(cx - s * 0.22f, cy + s * 0.10f), s * 0.26f, color, 16);
                d->AddCircleFilled(ImVec2(cx + s * 0.22f, cy + s * 0.10f), s * 0.26f, color, 16);
                d->AddTriangleFilled(
                    ImVec2(cx - s * 0.08f, cy + s * 0.04f),
                    ImVec2(cx + s * 0.08f, cy + s * 0.04f),
                    ImVec2(cx, cy + s * 0.56f), color);
                break;
            }
            case 1: {
                const float r = s * 0.28f;
                d->AddCircleFilled(ImVec2(cx - r * 0.86f, cy - r * 0.32f), r, color, 16);
                d->AddCircleFilled(ImVec2(cx + r * 0.86f, cy - r * 0.32f), r, color, 16);
                d->AddTriangleFilled(
                    ImVec2(cx - s * 0.49f, cy - r * 0.12f),
                    ImVec2(cx + s * 0.49f, cy - r * 0.12f),
                    ImVec2(cx, cy + s * 0.53f), color);
                break;
            }
            case 2: {
                ImVec2 p[4]{
                    ImVec2(cx, cy - s * 0.53f),
                    ImVec2(cx + s * 0.35f, cy),
                    ImVec2(cx, cy + s * 0.53f),
                    ImVec2(cx - s * 0.35f, cy)
                };
                d->AddConvexPolyFilled(p, 4, color);
                break;
            }
            default: {
                d->AddCircleFilled(ImVec2(cx, cy - s * 0.27f), s * 0.26f, color, 16);
                d->AddCircleFilled(ImVec2(cx - s * 0.30f, cy + s * 0.10f), s * 0.26f, color, 16);
                d->AddCircleFilled(ImVec2(cx + s * 0.30f, cy + s * 0.10f), s * 0.26f, color, 16);
                d->AddTriangleFilled(
                    ImVec2(cx - s * 0.08f, cy + s * 0.04f),
                    ImVec2(cx + s * 0.08f, cy + s * 0.04f),
                    ImVec2(cx, cy + s * 0.56f), color);
                break;
            }
            }
        }

        static void DrawCard(ImDrawList* d, const Rect& r, const Card& card, bool faceDown) {
            const float radius = r.w * 0.12f;
            d->AddRectFilled(ImVec2(r.x + 1.5f, r.y + 2.5f), ImVec2(r.Right() + 1.5f, r.Bottom() + 2.5f),
                Col(0, 0, 0, 60), radius);

            if (faceDown) {
                d->AddRectFilled(ImVec2(r.x, r.y), ImVec2(r.Right(), r.Bottom()), Col(52, 48, 96), radius);
                d->AddRectFilled(ImVec2(r.x + r.w * 0.10f, r.y + r.h * 0.07f),
                    ImVec2(r.Right() - r.w * 0.10f, r.Bottom() - r.h * 0.07f), Col(38, 35, 74), radius * 0.7f);
                for (int i = 0; i < 5; ++i) {
                    const float t = (float)i / 4.0f;
                    const float lx = r.x + r.w * 0.18f + t * r.w * 0.64f;
                    d->AddLine(ImVec2(lx - r.w * 0.09f, r.y + r.h * 0.12f),
                        ImVec2(lx + r.w * 0.09f, r.Bottom() - r.h * 0.12f),
                        Col(120, 112, 190, 110), 1.0f);
                }
                d->AddRect(ImVec2(r.x, r.y), ImVec2(r.Right(), r.Bottom()), Col(160, 150, 230, 120), radius, 0, 1.0f);
                return;
            }

            d->AddRectFilled(ImVec2(r.x, r.y), ImVec2(r.Right(), r.Bottom()), Col(244, 244, 249), radius);
            d->AddRect(ImVec2(r.x, r.y), ImVec2(r.Right(), r.Bottom()), Col(198, 200, 212), radius, 0, 1.0f);

            const bool red = card.suit == 1 || card.suit == 2;
            const ImU32 ink = red ? Col(206, 48, 64) : Col(34, 35, 42);

            const char* label = RankLabel(card.rank);
            const float rankSize = r.w * 0.30f;
            const float rankW = TextWidth(label, rankSize);
            TextAt(d, r.x + (r.w - rankW) * 0.5f, r.y + r.h * 0.08f, label, ink, rankSize);

            DrawSuit(d, r.Cx(), r.y + r.h * 0.34f, r.w * 0.22f, card.suit, ink);
            DrawSuit(d, r.Cx(), r.y + r.h * 0.74f, r.w * 0.32f, card.suit, ink);
        }

        enum class BjPhase { Betting, Player, Dealer, Done };

        struct BjState {
            int bank = 1000;
            int bet = 50;
            std::vector<Card> deck;
            size_t pos = 0;
            std::vector<Card> player;
            std::vector<Card> dealer;
            BjPhase phase = BjPhase::Betting;
            int stake = 0;
            int outcome = 0;
            float dealerTimer = 0.0f;
            std::string message = "Place your bet and deal.";
        };

        static BjState g_bj;

        static int BjCardValue(const Card& c) {
            if (c.rank == 14) return 11;
            if (c.rank >= 10) return 10;
            return c.rank;
        }

        static int BjTotal(const std::vector<Card>& hand) {
            int sum = 0;
            int aces = 0;
            for (const Card& c : hand) {
                if (c.rank == 14) {
                    sum += 11;
                    ++aces;
                }
                else if (c.rank >= 10) {
                    sum += 10;
                }
                else {
                    sum += c.rank;
                }
            }
            while (sum > 21 && aces > 0) {
                sum -= 10;
                --aces;
            }
            return sum;
        }

        static bool BjBlackjack(const std::vector<Card>& hand) {
            return hand.size() == 2 && BjTotal(hand) == 21;
        }

        static Card BjDraw(BjState& s) {
            if (s.pos < s.deck.size()) return s.deck[s.pos++];
            return Card{ 2, 0 };
        }

        static void BjNewRound(BjState& s) {
            s.phase = BjPhase::Betting;
            s.stake = 0;
            s.outcome = 0;
            s.player.clear();
            s.dealer.clear();
            s.bet = std::clamp(s.bet, 10, std::max(10, s.bank));
            s.message = s.bank > 0 ? "Place your bet and deal." : "Out of chips. Rebuy to continue.";
        }

        static void BjDeal(BjState& s) {
            if (s.bank < 10) return;
            s.bet = std::clamp(s.bet, 10, s.bank);
            if (s.bank < s.bet) {
                s.message = "Not enough chips for that bet.";
                return;
            }

            FillDeck(s.deck);
            s.pos = 0;
            s.player.clear();
            s.dealer.clear();

            s.player.push_back(BjDraw(s));
            s.dealer.push_back(BjDraw(s));
            s.player.push_back(BjDraw(s));
            s.dealer.push_back(BjDraw(s));

            s.bank -= s.bet;
            s.stake = s.bet;
            s.outcome = 0;
            s.dealerTimer = 0.0f;
            s.phase = BjBlackjack(s.player) ? BjPhase::Dealer : BjPhase::Player;
            s.message = BjBlackjack(s.player) ? "Blackjack!" : "Your move.";
        }

        static void BjHit(BjState& s) {
            if (s.phase != BjPhase::Player) return;
            s.player.push_back(BjDraw(s));
            if (BjTotal(s.player) > 21) {
                s.phase = BjPhase::Dealer;
                s.message = "Bust.";
            }
        }

        static void BjStand(BjState& s) {
            if (s.phase == BjPhase::Player) s.phase = BjPhase::Dealer;
        }

        static void BjDouble(BjState& s) {
            if (s.phase != BjPhase::Player || s.player.size() != 2) return;
            if (s.bank < s.stake) {
                s.message = "Not enough chips to double.";
                return;
            }
            s.bank -= s.stake;
            s.stake *= 2;
            s.player.push_back(BjDraw(s));
            if (BjTotal(s.player) > 21) s.message = "Bust.";
            s.phase = BjPhase::Dealer;
        }

        static void BjResolve(BjState& s) {
            const int playerTotal = BjTotal(s.player);
            const int dealerTotal = BjTotal(s.dealer);
            const bool playerBj = BjBlackjack(s.player);
            const bool dealerBj = BjBlackjack(s.dealer);
            int payout = 0;

            if (playerTotal > 21) {
                s.outcome = 2;
                s.message = "Bust. Dealer wins.";
            }
            else if (playerBj && dealerBj) {
                payout = s.stake;
                s.outcome = 3;
                s.message = "Push. Both blackjack.";
            }
            else if (playerBj) {
                payout = s.stake + s.stake * 3 / 2;
                s.outcome = 4;
                s.message = "Blackjack. Paid 3 to 2.";
            }
            else if (dealerBj) {
                s.outcome = 2;
                s.message = "Dealer blackjack.";
            }
            else if (dealerTotal > 21) {
                payout = s.stake * 2;
                s.outcome = 1;
                s.message = "Dealer busts. You win.";
            }
            else if (playerTotal > dealerTotal) {
                payout = s.stake * 2;
                s.outcome = 1;
                s.message = "You win.";
            }
            else if (playerTotal < dealerTotal) {
                s.outcome = 2;
                s.message = "Dealer wins.";
            }
            else {
                payout = s.stake;
                s.outcome = 3;
                s.message = "Push.";
            }

            s.bank += payout;
            s.phase = BjPhase::Done;
        }

        static void BjUpdate(BjState& s, float dt) {
            if (s.phase != BjPhase::Dealer) return;

            s.dealerTimer += dt;
            if (s.dealerTimer < 0.35f) return;
            s.dealerTimer = 0.0f;

            if (BjBlackjack(s.player) || s.pos >= s.deck.size()) {
                BjResolve(s);
                return;
            }

            if (BjTotal(s.dealer) < 17) {
                s.dealer.push_back(BjDraw(s));
            }
            else {
                BjResolve(s);
            }
        }

        static void BjDrawHand(ImDrawList* d, float centerX, float topY,
            const std::vector<Card>& hand, float cardW, float cardH, int hideIndex) {
            if (hand.empty()) return;

            const float step = cardW * 0.72f;
            const float total = cardW + step * (float)(hand.size() - 1);
            float x = centerX - total * 0.5f;

            for (size_t i = 0; i < hand.size(); ++i) {
                const Rect r{ x, topY, cardW, cardH };
                DrawCard(d, r, hand[i], (int)i == hideIndex);
                x += step;
            }
        }

        static void DrawBlackjack(const Rect& area) {
            BjState& s = g_bj;
            BjUpdate(s, ImGui::GetIO().DeltaTime);

            ImDrawList* d = ImGui::GetWindowDrawList();
            const float controlsH = 96.0f;
            const Rect table{ area.x, area.y + 4.0f, area.w, area.h - controlsH };

            d->AddRectFilled(ImVec2(table.x, table.y), ImVec2(table.Right(), table.Bottom()), Col(38, 29, 54), 12.0f);
            d->AddRectFilled(ImVec2(table.x + 6.0f, table.y + 6.0f), ImVec2(table.Right() - 6.0f, table.Bottom() - 6.0f),
                Col(47, 35, 66), 10.0f);
            d->AddRect(ImVec2(table.x, table.y), ImVec2(table.Right(), table.Bottom()), Col(255, 255, 255, 26), 12.0f, 0, 1.5f);

            const float cardW = std::clamp(table.w * 0.105f, 44.0f, 58.0f);
            const float cardH = cardW * 1.38f;
            const bool hideHole = (s.phase == BjPhase::Betting || s.phase == BjPhase::Player);

            const float dealerTop = table.y + 46.0f;
            BjDrawHand(d, table.Cx(), dealerTop, s.dealer, cardW, cardH, hideHole ? 1 : -1);

            TextAt(d, table.x + 16.0f, table.y + 12.0f, "DEALER", Col(214, 208, 232, 220), 12.0f);
            if (!s.dealer.empty()) {
                char buf[16];
                const int shown = hideHole ? BjCardValue(s.dealer[0]) : BjTotal(s.dealer);
                snprintf(buf, sizeof(buf), "%d", shown);
                TextAt(d, table.x + 78.0f, table.y + 12.0f, buf, Col(224, 180, 100), 12.0f);
            }

            const float playerTop = table.Bottom() - 34.0f - cardH;
            BjDrawHand(d, table.Cx(), playerTop, s.player, cardW, cardH, -1);

            TextAt(d, table.x + 16.0f, table.Bottom() - 22.0f, "YOU", Col(240, 240, 248, 230), 12.0f);
            if (!s.player.empty()) {
                char buf[16];
                snprintf(buf, sizeof(buf), "%d", BjTotal(s.player));
                TextAt(d, table.x + 52.0f, table.Bottom() - 23.0f, buf, Col(240, 205, 110), 13.0f);
            }

            char bankBuf[48];
            snprintf(bankBuf, sizeof(bankBuf), "BANK %d", s.bank);
            TextAt(d, table.Right() - 16.0f - TextWidth(bankBuf, 13.0f), table.y + 12.0f, bankBuf,
                Col(240, 205, 110, 240), 13.0f);

            char betBuf[32];
            snprintf(betBuf, sizeof(betBuf), "BET %d", s.stake > 0 ? s.stake : s.bet);
            TextAt(d, table.Right() - 16.0f - TextWidth(betBuf, 12.0f), table.y + 31.0f, betBuf,
                Col(205, 200, 216, 220), 12.0f);

            {
                const float messageSize = 14.0f;
                const float tw = TextWidth(s.message.c_str(), messageSize);
                const Rect banner{ table.Cx() - tw * 0.5f - 14.0f, table.Cy() - 15.0f, tw + 28.0f, 30.0f };
                ImU32 messageColor = Col(235, 235, 245);
                if (s.outcome == 1 || s.outcome == 4) messageColor = Col(130, 226, 164);
                else if (s.outcome == 2) messageColor = Col(255, 116, 124);
                else if (s.outcome == 3) messageColor = Col(255, 194, 100);

                d->AddRectFilled(ImVec2(banner.x, banner.y), ImVec2(banner.Right(), banner.Bottom()),
                    Col(14, 10, 22, 190), 8.0f);
                TextIn(d, banner, s.message.c_str(), messageColor, messageSize);
            }

            const float ctrlY = table.Bottom() + 10.0f;
            const float gap = 6.0f;

            if (s.phase == BjPhase::Player) {
                const float aw = 104.0f;
                const float rowW = aw * 3.0f + gap * 2.0f;
                float x = table.Cx() - rowW * 0.5f;

                const Rect rHit{ x, ctrlY, aw, 34.0f };
                x += aw + gap;
                const Rect rStand{ x, ctrlY, aw, 34.0f };
                x += aw + gap;
                const Rect rDouble{ x, ctrlY, aw, 34.0f };

                if (GameButton(d, rHit, "HIT", Col(48, 96, 170), true, "bj_hit")) BjHit(s);
                if (GameButton(d, rStand, "STAND", Col(42, 42, 52), true, "bj_stand")) BjStand(s);
                if (GameButton(d, rDouble, "DOUBLE", Col(160, 66, 66),
                        s.player.size() == 2 && s.bank >= s.stake, "bj_double")) {
                    BjDouble(s);
                }
            }
            else if (s.phase == BjPhase::Dealer) {
                const Rect r{ table.Cx() - 80.0f, ctrlY, 160.0f, 34.0f };
                TextIn(d, r, "Dealer draws...", Col(205, 200, 216, 200), 14.0f);
            }
            else if (s.phase == BjPhase::Done) {
                const float bw = 150.0f;
                const Rect r{ table.Cx() - bw * 0.5f, ctrlY, bw, 34.0f };
                if (GameButton(d, r, "NEW HAND", Col(52, 132, 82), true, "bj_new")) BjNewRound(s);

                if (s.bank < 10) {
                    const Rect rb{ table.Cx() - bw * 0.5f, ctrlY + 40.0f, bw, 30.0f };
                    if (GameButton(d, rb, "REBUY 1000", Col(64, 96, 180), true, "bj_rebuy_done")) {
                        s.bank = 1000;
                        BjNewRound(s);
                    }
                }
            }
            else {
                s.bet = std::clamp(s.bet, 10, std::max(10, s.bank));

                const float minusW = 38.0f;
                const float amountW = 92.0f;
                const float plusW = 38.0f;
                const float maxW = 60.0f;
                const float rowW = minusW + amountW + plusW + maxW + gap * 3.0f;
                float x = table.Cx() - rowW * 0.5f;

                const Rect rMinus{ x, ctrlY, minusW, 30.0f };
                x += minusW + gap;
                const Rect rAmount{ x, ctrlY, amountW, 30.0f };
                x += amountW + gap;
                const Rect rPlus{ x, ctrlY, plusW, 30.0f };
                x += plusW + gap;
                const Rect rMax{ x, ctrlY, maxW, 30.0f };

                if (GameButton(d, rMinus, "-", Col(42, 42, 52), s.bet > 10, "bj_minus")) {
                    s.bet = std::max(10, s.bet - 10);
                }
                if (GameButton(d, rPlus, "+", Col(42, 42, 52), s.bet < s.bank, "bj_plus")) {
                    s.bet = std::min(s.bank, s.bet + 10);
                }
                if (GameButton(d, rMax, "MAX", Col(42, 42, 52), s.bank > s.bet, "bj_max")) {
                    s.bet = s.bank;
                }

                d->AddRectFilled(ImVec2(rAmount.x, rAmount.y), ImVec2(rAmount.Right(), rAmount.Bottom()),
                    Col(18, 16, 24), 6.0f);
                d->AddRect(ImVec2(rAmount.x, rAmount.y), ImVec2(rAmount.Right(), rAmount.Bottom()),
                    Col(255, 255, 255, 30), 6.0f, 0, 1.0f);
                char amountBuf[24];
                snprintf(amountBuf, sizeof(amountBuf), "%d", s.bet);
                TextIn(d, rAmount, amountBuf, Col(240, 205, 110), 15.0f);

                const float dealW = 150.0f;
                const Rect rDeal{ table.Cx() - dealW * 0.5f, ctrlY + 38.0f, dealW, 34.0f };

                if (s.bank < 10) {
                    if (GameButton(d, rDeal, "REBUY 1000", Col(64, 96, 180), true, "bj_rebuy_bet")) {
                        s.bank = 1000;
                        BjNewRound(s);
                    }
                }
                else if (GameButton(d, rDeal, "DEAL", Col(52, 132, 82),
                        s.bank >= s.bet && s.bet > 0, "bj_deal")) {
                    BjDeal(s);
                }
            }
        }

        enum class BetKind { Red, Black, Odd, Even, Low, High, Straight };

        struct RouletteBet {
            BetKind kind = BetKind::Straight;
            int number = -1;
            int amount = 0;
        };

        struct RouletteState {
            int bank = 1000;
            int chip = 10;
            std::vector<RouletteBet> bets;
            bool spinning = false;
            float spinTime = 0.0f;
            float angle = 0.0f;
            float startAngle = 0.0f;
            float targetAngle = 0.0f;
            int result = -1;
            int lastWin = 0;
            std::string message = "Pick a chip, place bets, then spin.";
        };

        static RouletteState g_roulette;

        static const int kRouletteOrder[37] = {
            0, 32, 15, 19, 4, 21, 2, 25, 17, 34, 6, 27, 13, 36, 11, 30, 8, 23, 10,
            5, 24, 16, 33, 1, 20, 14, 31, 9, 22, 18, 29, 7, 28, 12, 35, 3, 26
        };

        static bool IsRedNumber(int n) {
            switch (n) {
            case 1: case 3: case 5: case 7: case 9: case 12: case 14: case 16:
            case 18: case 19: case 21: case 23: case 25: case 27: case 30: case 32:
            case 34: case 36:
                return true;
            default:
                return false;
            }
        }

        static int RouletteTotal(const RouletteState& s) {
            int total = 0;
            for (const RouletteBet& bet : s.bets) total += bet.amount;
            return total;
        }

        static int RouletteBetAmount(const RouletteState& s, BetKind kind, int number) {
            for (const RouletteBet& bet : s.bets) {
                if (bet.kind == kind && bet.number == number) return bet.amount;
            }
            return 0;
        }

        static void RoulettePlace(RouletteState& s, BetKind kind, int number) {
            if (s.spinning) return;
            if (s.bank - RouletteTotal(s) < s.chip) return;

            for (RouletteBet& bet : s.bets) {
                if (bet.kind == kind && bet.number == number) {
                    bet.amount += s.chip;
                    return;
                }
            }
            s.bets.push_back(RouletteBet{ kind, number, s.chip });
        }

        static int RouletteIndexOf(int number) {
            for (int i = 0; i < 37; ++i) {
                if (kRouletteOrder[i] == number) return i;
            }
            return 0;
        }

        static void RouletteSpin(RouletteState& s) {
            const int total = RouletteTotal(s);
            if (s.spinning || total <= 0 || s.bank < total) return;

            s.bank -= total;
            std::uniform_int_distribution<int> dist(0, 36);
            s.result = dist(Rng());
            s.lastWin = 0;
            s.spinTime = 0.0f;
            s.spinning = true;
            s.message = "Spinning...";

            const float seg = (kPi * 2.0f) / 37.0f;
            const int index = RouletteIndexOf(s.result);
            float finalAngle = -kPi * 0.5f - ((float)index + 0.5f) * seg;
            while (finalAngle < 0.0f) finalAngle += kPi * 2.0f;
            while (finalAngle >= kPi * 2.0f) finalAngle -= kPi * 2.0f;

            s.startAngle = s.angle;
            float delta = finalAngle - s.angle;
            while (delta < 0.0f) delta += kPi * 2.0f;
            s.targetAngle = s.angle + kPi * 2.0f * 4.0f + delta;
        }

        static void RouletteResolve(RouletteState& s) {
            int payout = 0;
            for (const RouletteBet& bet : s.bets) {
                bool win = false;
                switch (bet.kind) {
                case BetKind::Red: win = s.result != 0 && IsRedNumber(s.result); break;
                case BetKind::Black: win = s.result != 0 && !IsRedNumber(s.result); break;
                case BetKind::Odd: win = s.result != 0 && (s.result % 2) == 1; break;
                case BetKind::Even: win = s.result != 0 && (s.result % 2) == 0; break;
                case BetKind::Low: win = s.result >= 1 && s.result <= 18; break;
                case BetKind::High: win = s.result >= 19 && s.result <= 36; break;
                case BetKind::Straight: win = s.result == bet.number; break;
                }
                if (win) payout += bet.amount * (bet.kind == BetKind::Straight ? 36 : 2);
            }

            s.bank += payout;
            s.lastWin = payout;
            s.spinning = false;

            const char* colorName = s.result == 0 ? "green" : (IsRedNumber(s.result) ? "red" : "black");
            char buf[96];
            if (payout > 0) snprintf(buf, sizeof(buf), "%d %s. You win %d.", s.result, colorName, payout);
            else snprintf(buf, sizeof(buf), "%d %s. No win.", s.result, colorName);
            s.message = buf;
            s.bets.clear();

            while (s.angle >= kPi * 2.0f) s.angle -= kPi * 2.0f;
        }

        static void RouletteUpdate(RouletteState& s, float dt) {
            if (!s.spinning) return;

            constexpr float duration = 3.2f;
            s.spinTime += dt;
            const float t = std::clamp(s.spinTime / duration, 0.0f, 1.0f);
            const float ease = 1.0f - std::pow(1.0f - t, 3.0f);
            s.angle = s.startAngle + (s.targetAngle - s.startAngle) * ease;

            if (s.spinTime >= duration) RouletteResolve(s);
        }

        static void DrawRouletteWheel(ImDrawList* d, float cx, float cy, float radius,
            float angle, int result, bool spinning) {
            const float seg = (kPi * 2.0f) / 37.0f;

            d->AddCircleFilled(ImVec2(cx, cy), radius + 3.0f, Col(22, 18, 32), 72);

            for (int i = 0; i < 37; ++i) {
                const int number = kRouletteOrder[i];
                const float a0 = angle + (float)i * seg;
                const float a1 = a0 + seg;

                ImU32 color = Col(30, 30, 38);
                if (number == 0) color = Col(42, 140, 88);
                else if (IsRedNumber(number)) color = Col(178, 52, 62);

                d->AddTriangleFilled(
                    ImVec2(cx, cy),
                    ImVec2(cx + std::cos(a0) * radius, cy + std::sin(a0) * radius),
                    ImVec2(cx + std::cos(a1) * radius, cy + std::sin(a1) * radius), color);
            }

            d->AddCircle(ImVec2(cx, cy), radius, Col(244, 240, 255, 80), 96, 2.0f);
            d->AddCircleFilled(ImVec2(cx, cy), radius * 0.58f, Col(26, 22, 38), 72);
            d->AddCircle(ImVec2(cx, cy), radius * 0.58f, Col(255, 255, 255, 36), 72, 1.5f);
            d->AddCircleFilled(ImVec2(cx, cy), radius * 0.15f, Col(40, 35, 54), 32);

            d->AddCircleFilled(ImVec2(cx, cy - radius * 0.84f), 4.5f, Col(248, 246, 255));

            d->AddTriangleFilled(
                ImVec2(cx - 7.0f, cy - radius - 12.0f),
                ImVec2(cx + 7.0f, cy - radius - 12.0f),
                ImVec2(cx, cy - radius + 2.0f),
                Col(240, 226, 255));

            if (!spinning && result >= 0) {
                char label[8];
                snprintf(label, sizeof(label), "%d", result);
                const ImU32 color = result == 0 ? Col(90, 210, 140)
                    : (IsRedNumber(result) ? Col(255, 122, 130) : Col(220, 220, 232));
                const float tw = TextWidth(label, 26.0f);
                TextAt(d, cx - tw * 0.5f, cy - 17.0f, label, color, 26.0f);

                const char* tint = result == 0 ? "GREEN" : (IsRedNumber(result) ? "RED" : "BLACK");
                const float cw = TextWidth(tint, 11.0f);
                TextAt(d, cx - cw * 0.5f, cy + 13.0f, tint, Col(210, 205, 225), 11.0f);
            }
        }

        static void DrawRoulette(const Rect& area) {
            RouletteState& s = g_roulette;
            RouletteUpdate(s, ImGui::GetIO().DeltaTime);

            ImDrawList* d = ImGui::GetWindowDrawList();

            const float wheelW = 236.0f;
            const Rect wheelBox{ area.x, area.y + 4.0f, wheelW, area.h - 8.0f };
            const Rect board{ wheelBox.Right() + 14.0f, area.y + 4.0f, area.w - wheelW - 14.0f, area.h - 8.0f };

            Panel(d, wheelBox);
            Panel(d, board);

            const float radius = std::min(wheelBox.w * 0.40f, (wheelBox.h - 190.0f) * 0.5f);
            const float wheelCy = wheelBox.y + 20.0f + radius;
            DrawRouletteWheel(d, wheelBox.Cx(), wheelCy, radius, s.angle, s.result, s.spinning);

            const float infoY = wheelCy + radius + 16.0f;
            char bankBuf[48];
            snprintf(bankBuf, sizeof(bankBuf), "BANK  %d", s.bank);
            TextIn(d, Rect{ wheelBox.x + 10.0f, infoY, wheelBox.w - 20.0f, 22.0f }, bankBuf,
                Col(240, 205, 110, 240), 15.0f);
            TextIn(d, Rect{ wheelBox.x + 10.0f, infoY + 26.0f, wheelBox.w - 20.0f, 18.0f },
                s.spinning ? "SPINNING" : "GOOD LUCK", Col(190, 185, 205, 220), 11.0f);
            TextIn(d, Rect{ wheelBox.x + 10.0f, infoY + 50.0f, wheelBox.w - 20.0f, 40.0f },
                s.message.c_str(), Col(220, 216, 232), 12.0f);

            const float pad = 10.0f;
            const float bx = board.x + pad;
            const float bw = board.w - pad * 2.0f;
            float y = board.y + pad;

            char bankText[48];
            snprintf(bankText, sizeof(bankText), "BANK %d", s.bank);
            TextAt(d, bx, y + 1.0f, bankText, Col(240, 205, 110, 240), 13.0f);

            char betText[48];
            snprintf(betText, sizeof(betText), "BET %d", RouletteTotal(s));
            TextAt(d, bx + bw - TextWidth(betText, 13.0f), y + 1.0f, betText, Col(220, 216, 232, 230), 13.0f);
            y += 22.0f;

            const int chips[4] = { 1, 5, 25, 100 };
            const char* chipIds[4] = { "rou_chip1", "rou_chip5", "rou_chip25", "rou_chip100" };
            const float chipGap = 6.0f;
            const float chipW = (bw - chipGap * 3.0f) / 4.0f;

            for (int i = 0; i < 4; ++i) {
                const Rect r{ bx + (float)i * (chipW + chipGap), y, chipW, 28.0f };
                const bool selected = s.chip == chips[i];
                const ImU32 fill = selected ? ImGui::GetColorU32(Style::Accent) : Col(44, 42, 56);
                char label[16];
                snprintf(label, sizeof(label), "%d", chips[i]);

                if (GameButton(d, r, label, fill, !s.spinning, chipIds[i])) s.chip = chips[i];
                if (selected) {
                    d->AddRect(ImVec2(r.x, r.y), ImVec2(r.Right(), r.Bottom()),
                        Col(255, 255, 255, 110), 6.0f, 0, 1.5f);
                }
            }

            y += 34.0f;

            struct OutsideBet {
                const char* label;
                BetKind kind;
                ImU32 fill;
            };

            const OutsideBet outside[6]{
                { "RED", BetKind::Red, Col(150, 48, 58) },
                { "BLACK", BetKind::Black, Col(36, 36, 46) },
                { "ODD", BetKind::Odd, Col(46, 44, 58) },
                { "EVEN", BetKind::Even, Col(46, 44, 58) },
                { "1-18", BetKind::Low, Col(46, 44, 58) },
                { "19-36", BetKind::High, Col(46, 44, 58) }
            };

            const char* outsideIds[6] = { "rou_red", "rou_black", "rou_odd", "rou_even", "rou_low", "rou_high" };
            const float outGap = 6.0f;
            const float outW = (bw - outGap * 2.0f) / 3.0f;

            for (int i = 0; i < 6; ++i) {
                const int row = i / 3;
                const int col = i % 3;
                const Rect r{ bx + (float)col * (outW + outGap), y + (float)row * 32.0f, outW, 28.0f };

                if (GameButton(d, r, outside[i].label, outside[i].fill, !s.spinning, outsideIds[i])) {
                    RoulettePlace(s, outside[i].kind, -1);
                }

                const int amount = RouletteBetAmount(s, outside[i].kind, -1);
                if (amount > 0) {
                    char amountText[16];
                    snprintf(amountText, sizeof(amountText), "%d", amount);
                    TextAt(d, r.Right() - TextWidth(amountText, 11.0f) - 6.0f,
                        r.Bottom() - 15.0f, amountText, Col(255, 218, 140), 11.0f);
                }
            }

            y += 68.0f;

            const int columns = 7;
            const float cellGap = 4.0f;
            const float cellW = (bw - cellGap * (columns - 1)) / (float)columns;
            const float cellH = 26.0f;
            const float cellStep = cellH + cellGap;

            for (int n = 0; n < 37; ++n) {
                const int row = n / columns;
                const int col = n % columns;
                const Rect r{ bx + (float)col * (cellW + cellGap), y + (float)row * cellStep, cellW, cellH };

                ImU32 fill = Col(34, 34, 42);
                if (n == 0) fill = Col(42, 140, 88);
                else if (IsRedNumber(n)) fill = Col(156, 46, 56);

                char label[8];
                char id[10];
                snprintf(label, sizeof(label), "%d", n);
                snprintf(id, sizeof(id), "rou_n%d", n);

                if (GameButton(d, r, label, fill, !s.spinning, id)) {
                    RoulettePlace(s, BetKind::Straight, n);
                }

                const int amount = RouletteBetAmount(s, BetKind::Straight, n);
                if (amount > 0) {
                    d->AddRect(ImVec2(r.x, r.y), ImVec2(r.Right(), r.Bottom()), Col(255, 214, 130, 230), 6.0f, 0, 1.5f);
                    char amountText[16];
                    snprintf(amountText, sizeof(amountText), "%d", amount);
                    TextAt(d, r.Right() - TextWidth(amountText, 10.0f) - 4.0f,
                        r.Bottom() - 13.0f, amountText, Col(255, 228, 158), 10.0f);
                }
            }

            y += (float)6 * cellStep + 8.0f;

            const float undoW = 62.0f;
            const float clearW = 68.0f;
            const float spinW = bw - undoW - clearW - 12.0f;

            const Rect rUndo{ bx, y, undoW, 36.0f };
            const Rect rClear{ bx + undoW + 6.0f, y, clearW, 36.0f };
            const Rect rSpin{ bx + undoW + clearW + 12.0f, y, spinW, 36.0f };

            if (GameButton(d, rUndo, "UNDO", Col(44, 42, 56), !s.spinning && !s.bets.empty(), "rou_undo")) {
                s.bets.pop_back();
            }
            if (GameButton(d, rClear, "CLEAR", Col(44, 42, 56), !s.spinning && !s.bets.empty(), "rou_clear")) {
                s.bets.clear();
            }

            if (s.bank <= 0 && !s.spinning) {
                if (GameButton(d, rSpin, "REBUY 1000", Col(64, 96, 180), true, "rou_rebuy")) {
                    s.bank = 1000;
                    s.message = "Rebought. Place your bets.";
                }
            }
            else if (GameButton(d, rSpin, "SPIN", Col(52, 132, 82),
                    !s.spinning && RouletteTotal(s) > 0, "rou_spin")) {
                RouletteSpin(s);
            }
        }

        struct PkValue {
            int cat = 0;
            std::array<int, 5> tie{ -1, -1, -1, -1, -1 };
        };

        static bool PkValueLess(const PkValue& a, const PkValue& b) {
            if (a.cat != b.cat) return a.cat < b.cat;
            return a.tie < b.tie;
        }

        static bool PkValueEqual(const PkValue& a, const PkValue& b) {
            return a.cat == b.cat && a.tie == b.tie;
        }

        static PkValue PkEval5(const std::array<Card, 5>& cards) {
            std::array<int, 5> ranks{};
            for (int i = 0; i < 5; ++i) ranks[(size_t)i] = cards[(size_t)i].rank;
            std::sort(ranks.begin(), ranks.end(), std::greater<int>());

            bool flush = true;
            for (int i = 1; i < 5; ++i) {
                if (cards[(size_t)i].suit != cards[0].suit) {
                    flush = false;
                    break;
                }
            }

            int counts[15]{};
            for (int v : ranks) ++counts[v];

            std::vector<std::pair<int, int>> groups;
            for (int v = 14; v >= 2; --v) {
                if (counts[v] > 0) groups.emplace_back(counts[v], v);
            }
            std::sort(groups.begin(), groups.end(), [](const std::pair<int, int>& a, const std::pair<int, int>& b) {
                if (a.first != b.first) return a.first > b.first;
                return a.second > b.second;
            });

            std::vector<int> uniq;
            for (int v = 14; v >= 2; --v) {
                if (counts[v] > 0) uniq.push_back(v);
            }

            bool straight = false;
            int straightHigh = 0;
            if (uniq.size() == 5) {
                if (uniq[0] - uniq[4] == 4) {
                    straight = true;
                    straightHigh = uniq[0];
                }
                else if (uniq[0] == 14 && uniq[1] == 5 && uniq[2] == 4 && uniq[3] == 3 && uniq[4] == 2) {
                    straight = true;
                    straightHigh = 5;
                }
            }

            PkValue hv;

            if (straight && flush) {
                hv.cat = 8;
                hv.tie = { straightHigh, -1, -1, -1, -1 };
            }
            else if (groups[0].first == 4) {
                hv.cat = 7;
                hv.tie = { groups[0].second, groups[1].second, -1, -1, -1 };
            }
            else if (groups[0].first == 3 && groups[1].first == 2) {
                hv.cat = 6;
                hv.tie = { groups[0].second, groups[1].second, -1, -1, -1 };
            }
            else if (flush) {
                hv.cat = 5;
                hv.tie = { ranks[0], ranks[1], ranks[2], ranks[3], ranks[4] };
            }
            else if (straight) {
                hv.cat = 4;
                hv.tie = { straightHigh, -1, -1, -1, -1 };
            }
            else if (groups[0].first == 3) {
                std::vector<int> kick;
                for (int v : uniq) {
                    if (v != groups[0].second) kick.push_back(v);
                }
                hv.cat = 3;
                hv.tie = { groups[0].second,
                    kick.empty() ? -1 : kick[0],
                    kick.size() > 1 ? kick[1] : -1, -1, -1 };
            }
            else if (groups[0].first == 2 && groups[1].first == 2) {
                const int highPair = groups[0].second;
                const int lowPair = groups[1].second;
                int kicker = -1;
                for (int v : uniq) {
                    if (v != highPair && v != lowPair) kicker = v;
                }
                hv.cat = 2;
                hv.tie = { highPair, lowPair, kicker, -1, -1 };
            }
            else if (groups[0].first == 2) {
                const int pairRank = groups[0].second;
                std::vector<int> kick;
                for (int v : uniq) {
                    if (v != pairRank) kick.push_back(v);
                }
                hv.cat = 1;
                hv.tie = { pairRank,
                    kick.size() > 0 ? kick[0] : -1,
                    kick.size() > 1 ? kick[1] : -1,
                    kick.size() > 2 ? kick[2] : -1, -1 };
            }
            else {
                hv.cat = 0;
                hv.tie = { ranks[0], ranks[1], ranks[2], ranks[3], ranks[4] };
            }

            return hv;
        }

        static PkValue PkBestOf(const std::vector<Card>& cards) {
            PkValue best;
            bool has = false;
            const int n = (int)cards.size();
            if (n < 5) return best;

            int idx[5]{ 0, 1, 2, 3, 4 };

            while (true) {
                std::array<Card, 5> hand{};
                for (int i = 0; i < 5; ++i) hand[(size_t)i] = cards[(size_t)idx[i]];

                const PkValue value = PkEval5(hand);
                if (!has || PkValueLess(best, value)) {
                    best = value;
                    has = true;
                }

                int i = 4;
                while (i >= 0 && idx[i] == n - 5 + i) --i;
                if (i < 0) break;
                ++idx[i];
                for (int j = i + 1; j < 5; ++j) idx[j] = idx[j - 1] + 1;
            }

            return best;
        }

        static const char* PkCategoryName(int cat) {
            switch (cat) {
            case 8: return "straight flush";
            case 7: return "four of a kind";
            case 6: return "full house";
            case 5: return "flush";
            case 4: return "straight";
            case 3: return "three of a kind";
            case 2: return "two pair";
            case 1: return "a pair";
            default: return "high card";
            }
        }

        static const char* const kPkHandNames[10]{
            "ROYAL FLUSH", "STRAIGHT FLUSH", "FOUR OF A KIND", "FULL HOUSE",
            "FLUSH", "STRAIGHT", "THREE OF A KIND", "TWO PAIR", "ONE PAIR", "HIGH CARD"
        };

        static float PkCategoryStrength(const PkValue& v) {
            switch (v.cat) {
            case 8: return 1.00f;
            case 7: return 0.95f;
            case 6: return 0.88f;
            case 5: return 0.80f;
            case 4: return 0.72f;
            case 3: return 0.64f;
            case 2: return 0.53f;
            case 1: return 0.36f + (v.tie[0] - 2) / 12.0f * 0.10f;
            default: return 0.10f + (v.tie[0] - 2) / 12.0f * 0.25f;
            }
        }

        static float PkPreflopStrength(const Card& a, const Card& b) {
            const int hi = std::max(a.rank, b.rank);
            const int lo = std::min(a.rank, b.rank);

            float s = 0.0f;
            if (a.rank == b.rank) {
                s = 0.50f + (hi - 2) / 12.0f * 0.45f;
            }
            else {
                s = 0.20f + ((hi - 2) + (lo - 2)) / 24.0f * 0.44f;
                if (a.suit == b.suit) s += 0.06f;
                if (hi - lo == 1) s += 0.05f;
                if (hi >= 12 && lo >= 10) s += 0.05f;
            }

            return std::clamp(s, 0.05f, 0.98f);
        }

        static float PkHandStrength(const std::vector<Card>& hole, const std::vector<Card>& board) {
            if (hole.size() < 2) return 0.30f;
            if (board.empty()) return PkPreflopStrength(hole[0], hole[1]);

            std::vector<Card> all = hole;
            all.insert(all.end(), board.begin(), board.end());
            if (all.size() < 5) return PkPreflopStrength(hole[0], hole[1]);

            return PkCategoryStrength(PkBestOf(all));
        }

        constexpr int kPkSeats = 4;
        constexpr int kPkSmallBlind = 10;
        constexpr int kPkBigBlind = 20;

        static const char* const kPkNames[kPkSeats]{ "You", "Bot 2", "Bot 3", "Bot 4" };

        enum class PkStreet { Idle, Preflop, Flop, Turn, River };
        enum class PkAction { None, Fold, Check, Call, Raise };

        struct PkSeat {
            int stack = 1000;
            int commit = 0;
            int total = 0;
            bool folded = false;
            bool allIn = false;
            bool acted = false;
            bool inHand = false;
            bool out = false;
            int elimSeq = -1;
            int handsWon = 0;
            float aggression = 0.5f;
            float bluff = 0.12f;
            float tightness = 0.5f;
            std::vector<Card> hole;
            PkAction last = PkAction::None;
            PkValue shown = PkValue{};
            bool shownCards = false;
        };

        struct PkState {
            bool inited = false;
            std::array<PkSeat, kPkSeats> seats{};
            std::vector<Card> deck;
            size_t pos = 0;
            std::vector<Card> board;
            int dealer = -1;
            int toAct = -1;
            int currentBet = 0;
            int minRaise = kPkBigBlind;
            int pot = 0;
            int handNo = 0;
            int raiseAmount = kPkBigBlind;
            bool inRound = false;
            PkStreet street = PkStreet::Idle;
            float botTimer = 0.0f;
            std::string message = "Press NEW HAND to sit down.";
            bool reveal = false;
            std::vector<int> winners;
            std::string resultHand;
            bool matchOver = false;
            int elimCounter = 0;
            std::vector<int> standings;
        };

        static PkState& PkGet() {
            static PkState g;

            if (!g.inited) {
                g.inited = true;
                std::uniform_real_distribution<float> unit(0.0f, 1.0f);

                for (PkSeat& s : g.seats) {
                    s.stack = 1000;
                    s.aggression = 0.35f + 0.40f * unit(Rng());
                    s.bluff = 0.06f + 0.16f * unit(Rng());
                    s.tightness = 0.35f + 0.35f * unit(Rng());
                }
            }

            return g;
        }

        static Card PkDraw(PkState& g) {
            if (g.pos < g.deck.size()) return g.deck[g.pos++];
            return Card{ 2, 0 };
        }

        static int PkSumTotals(const PkState& g) {
            int sum = 0;
            for (const PkSeat& s : g.seats) sum += s.total;
            return sum;
        }

        static int PkNextActor(const PkState& g, int from) {
            for (int i = 1; i <= kPkSeats; ++i) {
                const int idx = (from + i) & (kPkSeats - 1);
                const PkSeat& s = g.seats[(size_t)idx];
                if (!s.inHand || s.folded || s.allIn) continue;
                if (!s.acted || s.commit < g.currentBet) return idx;
            }
            return -1;
        }

        static int PkNextLive(const PkState& g, int from) {
            for (int i = 1; i <= kPkSeats; ++i) {
                const int idx = (from + i) & (kPkSeats - 1);
                if (!g.seats[(size_t)idx].out) return idx;
            }
            return -1;
        }

        static PkStreet PkNextStreet(PkStreet s) {
            switch (s) {
            case PkStreet::Preflop: return PkStreet::Flop;
            case PkStreet::Flop: return PkStreet::Turn;
            default: return PkStreet::River;
            }
        }

        static void PkBeginStreet(PkState& g, PkStreet street) {
            g.street = street;

            const int drawCount = (street == PkStreet::Flop) ? 3 : 1;
            for (int i = 0; i < drawCount; ++i) g.board.push_back(PkDraw(g));

            for (PkSeat& s : g.seats) {
                s.commit = 0;
                s.acted = false;
            }
            g.currentBet = 0;
            g.minRaise = kPkBigBlind;
            g.botTimer = 0.0f;
            g.pot = PkSumTotals(g);
        }

        static void PkComputeStandings(PkState& g) {
            std::vector<int> alive;
            std::vector<int> gone;

            for (int i = 0; i < kPkSeats; ++i) {
                if (g.seats[(size_t)i].out) gone.push_back(i);
                else alive.push_back(i);
            }

            std::sort(alive.begin(), alive.end(), [&](int a, int b) {
                return g.seats[(size_t)a].stack > g.seats[(size_t)b].stack;
            });

            std::sort(gone.begin(), gone.end(), [&](int a, int b) {
                return g.seats[(size_t)a].elimSeq > g.seats[(size_t)b].elimSeq;
            });

            g.standings = alive;
            g.standings.insert(g.standings.end(), gone.begin(), gone.end());
        }

        static void PkCheckEnd(PkState& g) {
            for (int i = 1; i < kPkSeats; ++i) {
                PkSeat& s = g.seats[(size_t)i];
                if (!s.out && s.stack <= 0) {
                    s.out = true;
                    s.inHand = false;
                    s.elimSeq = g.elimCounter++;
                }
            }

            bool playerBusted = false;
            if (!g.seats[0].out && g.seats[0].stack <= 0) {
                g.seats[0].out = true;
                g.seats[0].inHand = false;
                g.seats[0].elimSeq = g.elimCounter++;
                playerBusted = true;
            }

            int live = 0;
            for (const PkSeat& s : g.seats) {
                if (!s.out) ++live;
            }

            if (live <= 1 || playerBusted) {
                g.matchOver = true;
                PkComputeStandings(g);
            }
        }

        static void PkNewMatch(PkState& g) {
            for (PkSeat& s : g.seats) {
                s.stack = 1000;
                s.commit = 0;
                s.total = 0;
                s.folded = false;
                s.allIn = false;
                s.acted = false;
                s.inHand = false;
                s.out = false;
                s.elimSeq = -1;
                s.handsWon = 0;
                s.hole.clear();
                s.last = PkAction::None;
                s.shown = PkValue{};
                s.shownCards = false;
            }

            g.board.clear();
            g.deck.clear();
            g.pos = 0;
            g.dealer = -1;
            g.toAct = -1;
            g.currentBet = 0;
            g.minRaise = kPkBigBlind;
            g.pot = 0;
            g.handNo = 0;
            g.raiseAmount = kPkBigBlind;
            g.inRound = false;
            g.street = PkStreet::Idle;
            g.botTimer = 0.0f;
            g.reveal = false;
            g.winners.clear();
            g.resultHand.clear();
            g.matchOver = false;
            g.elimCounter = 0;
            g.standings.clear();
            g.message = "New match. Press NEW HAND.";
        }

        static void PkFinish(PkState& g, std::string msg) {
            g.inRound = false;
            g.toAct = -1;
            g.street = PkStreet::Idle;
            g.message = std::move(msg);
            PkCheckEnd(g);
        }

        static void PkAwardUncontested(PkState& g, int winner) {
            const int amount = PkSumTotals(g);

            g.reveal = false;
            g.winners.clear();
            g.resultHand.clear();

            if (winner >= 0) {
                g.seats[(size_t)winner].stack += amount;
                ++g.seats[(size_t)winner].handsWon;
                g.winners.push_back(winner);
            }

            for (PkSeat& s : g.seats) s.total = 0;
            g.pot = 0;

            if (winner >= 0) {
                PkFinish(g, std::string(kPkNames[winner]) + " takes " + std::to_string(amount));
            }
            else {
                PkFinish(g, "Hand over.");
            }
        }

        static void PkShowdown(PkState& g) {
            g.reveal = true;
            g.winners.clear();

            for (int i = 0; i < kPkSeats; ++i) {
                PkSeat& s = g.seats[(size_t)i];
                s.shownCards = false;
                if (s.folded || s.out) continue;

                std::vector<Card> all = s.hole;
                all.insert(all.end(), g.board.begin(), g.board.end());
                s.shown = PkBestOf(all);
                s.shownCards = true;
            }

            std::vector<int> levels;
            for (const PkSeat& s : g.seats) {
                if (s.total > 0) levels.push_back(s.total);
            }
            std::sort(levels.begin(), levels.end());
            levels.erase(std::unique(levels.begin(), levels.end()), levels.end());

            std::array<int, kPkSeats> won{};
            int prev = 0;
            int overallWinner = -1;
            PkValue bestOverall;
            bool haveOverall = false;

            for (int level : levels) {
                int amount = 0;
                for (const PkSeat& s : g.seats) {
                    amount += std::max(0, std::min(s.total, level) - prev);
                }

                PkValue best;
                bool has = false;
                std::vector<int> winners;

                for (int i = 0; i < kPkSeats; ++i) {
                    const PkSeat& s = g.seats[(size_t)i];
                    if (s.folded || s.total < level) continue;

                    std::vector<Card> all = s.hole;
                    all.insert(all.end(), g.board.begin(), g.board.end());
                    const PkValue value = PkBestOf(all);

                    if (!has || PkValueLess(best, value)) {
                        best = value;
                        has = true;
                        winners.clear();
                        winners.push_back(i);
                    }
                    else if (PkValueEqual(best, value)) {
                        winners.push_back(i);
                    }
                }

                if (!winners.empty()) {
                    const int share = amount / (int)winners.size();
                    const int remainder = amount - share * (int)winners.size();

                    for (int i = 0; i < (int)winners.size(); ++i) {
                        won[(size_t)winners[(size_t)i]] += share + (i == 0 ? remainder : 0);
                    }

                    if (!haveOverall || PkValueLess(bestOverall, best)) {
                        bestOverall = best;
                        overallWinner = winners[0];
                        haveOverall = true;
                    }
                }

                prev = level;
            }

            int paid = 0;
            for (int i = 0; i < kPkSeats; ++i) {
                if (won[(size_t)i] > 0) {
                    PkSeat& s = g.seats[(size_t)i];
                    s.stack += won[(size_t)i];
                    ++s.handsWon;
                    g.winners.push_back(i);
                    ++paid;
                }
            }

            g.resultHand = (overallWinner >= 0) ? std::string(PkCategoryName(bestOverall.cat)) : std::string();

            std::string msg;
            if (overallWinner >= 0 && paid <= 1) {
                msg = std::string(kPkNames[overallWinner]) + " wins "
                    + std::to_string(won[(size_t)overallWinner])
                    + " with " + PkCategoryName(bestOverall.cat);
            }
            else if (overallWinner >= 0) {
                msg = "Split pot. " + std::string(PkCategoryName(bestOverall.cat));
            }
            else {
                msg = "Hand over.";
            }

            g.pot = 0;
            PkFinish(g, msg);
        }

        static int PkPostflopActor(const PkState& g) {
            int contenders = 0;
            for (const PkSeat& s : g.seats) {
                if (s.inHand && !s.folded) ++contenders;
            }
            if (contenders == 2 && g.dealer >= 0 && g.dealer < kPkSeats) {
                const PkSeat& d = g.seats[(size_t)g.dealer];
                if (d.inHand && !d.folded && !d.allIn && d.stack > 0) return g.dealer;
            }
            return PkNextActor(g, g.dealer);
        }

        static void PkResolveStreetEnd(PkState& g) {
            int alive = 0;
            int aliveSeat = -1;

            for (int i = 0; i < kPkSeats; ++i) {
                const PkSeat& s = g.seats[(size_t)i];
                if (s.inHand && !s.folded) {
                    ++alive;
                    aliveSeat = i;
                }
            }

            if (alive <= 1) {
                PkAwardUncontested(g, aliveSeat);
                return;
            }

            if (g.street == PkStreet::River) {
                PkShowdown(g);
                return;
            }

            int canAct = 0;
            for (const PkSeat& s : g.seats) {
                if (s.inHand && !s.folded && !s.allIn && s.stack > 0) ++canAct;
            }

            if (canAct < 2) {
                while (g.street != PkStreet::River) {
                    PkBeginStreet(g, PkNextStreet(g.street));
                }
                PkShowdown(g);
                return;
            }

            PkBeginStreet(g, PkNextStreet(g.street));
            g.toAct = PkPostflopActor(g);
            if (g.toAct == -1) PkResolveStreetEnd(g);
        }

        static void PkAct(PkState& g, int seat, PkAction action, int targetTo) {
            PkSeat& s = g.seats[(size_t)seat];

            switch (action) {
            case PkAction::Fold:
                s.folded = true;
                s.acted = true;
                s.last = PkAction::Fold;
                g.message = std::string(kPkNames[seat]) + " folds";
                break;

            case PkAction::Check:
                s.acted = true;
                s.last = PkAction::Check;
                g.message = std::string(kPkNames[seat]) + " checks";
                break;

            case PkAction::Call: {
                const int need = std::max(0, std::min(g.currentBet - s.commit, s.stack));
                s.stack -= need;
                s.commit += need;
                s.total += need;
                if (s.stack == 0) s.allIn = true;
                s.acted = true;
                s.last = need > 0 ? PkAction::Call : PkAction::Check;
                g.message = std::string(kPkNames[seat]) + (need > 0 ? " calls " + std::to_string(need) : " checks");
                break;
            }

            case PkAction::Raise: {
                const int prevBet = g.currentBet;
                const int want = std::max(targetTo, prevBet + g.minRaise);
                const int delta = std::clamp(want - s.commit, 0, s.stack);
                s.stack -= delta;
                s.commit += delta;
                s.total += delta;
                if (s.stack == 0) s.allIn = true;

                const bool increased = s.commit > prevBet;
                const bool fullRaise = increased && (s.commit - prevBet >= g.minRaise);

                if (increased) g.currentBet = s.commit;
                if (fullRaise) g.minRaise = s.commit - prevBet;

                s.acted = true;

                if (fullRaise) {
                    s.last = PkAction::Raise;
                    for (int i = 0; i < kPkSeats; ++i) {
                        if (i == seat) continue;
                        PkSeat& other = g.seats[(size_t)i];
                        if (other.inHand && !other.folded && !other.allIn) other.acted = false;
                    }
                    g.message = std::string(kPkNames[seat])
                        + (prevBet == 0 ? " bets " : " raises to ")
                        + std::to_string(g.currentBet);
                }
                else {
                    s.last = increased ? PkAction::Call : PkAction::Check;
                    g.message = std::string(kPkNames[seat])
                        + (increased ? " all-in for " : " checks ")
                        + std::to_string(s.commit);
                }
                break;
            }

            default:
                break;
            }

            g.pot = PkSumTotals(g);
            g.botTimer = 0.0f;
            g.toAct = PkNextActor(g, seat);

            if (g.toAct == -1) PkResolveStreetEnd(g);
        }

        static void PkBotAct(PkState& g, int seat) {
            PkSeat& s = g.seats[(size_t)seat];
            const int toCall = g.currentBet - s.commit;
            const int potNow = PkSumTotals(g);
            const float raw = PkHandStrength(s.hole, g.board);

            std::uniform_real_distribution<float> dist(0.0f, 1.0f);
            const float roll = dist(Rng());
            const bool bluffing = (roll < s.bluff);

            const float pressure = (toCall > 0)
                ? (float)toCall / (float)std::max(1, potNow + toCall)
                : 0.0f;
            const float suspicion = std::clamp(pressure - 0.35f, 0.0f, 1.0f) * (0.20f + 0.50f * s.bluff);
            const float defence = std::min(1.0f, raw + suspicion);

            if (toCall <= 0) {
                const bool bet = bluffing || raw > (0.62f - 0.12f * s.aggression);

                if (bet) {
                    const float sizing = (0.40f + 0.50f * s.aggression) * (0.60f + 0.80f * roll);
                    const int amount = std::clamp((int)(potNow * sizing), kPkBigBlind, s.stack);
                    PkAct(g, seat, PkAction::Raise, s.commit + amount);
                }
                else {
                    PkAct(g, seat, PkAction::Check, 0);
                }
            }
            else {
                const float foldLine = pressure + 0.05f - 0.12f * s.tightness;

                if (!bluffing && defence < foldLine && defence < 0.55f) {
                    PkAct(g, seat, PkAction::Fold, 0);
                }
                else if (defence > 0.80f && s.stack > toCall + kPkBigBlind && roll > 0.20f) {
                    const int raiseTo = g.currentBet + std::max(kPkBigBlind, (int)(potNow * 0.5f));
                    PkAct(g, seat, PkAction::Raise, raiseTo);
                }
                else {
                    PkAct(g, seat, PkAction::Call, 0);
                }
            }
        }

        static void PkUpdate(PkState& g, float dt) {
            if (!g.inRound || g.toAct < 0 || g.toAct == 0) return;

            g.botTimer += dt;
            if (g.botTimer >= 0.8f) {
                g.botTimer = 0.0f;
                PkBotAct(g, g.toAct);
            }
        }

        static void PkStartHand(PkState& g) {
            if (g.matchOver) {
                g.message = "Match over. Press NEW MATCH.";
                return;
            }

            if (g.seats[0].out || g.seats[0].stack <= 0) {
                g.message = "Out of chips.";
                return;
            }

            int live = 0;
            for (const PkSeat& s : g.seats) {
                if (!s.out) ++live;
            }
            if (live < 2) {
                g.matchOver = true;
                PkComputeStandings(g);
                g.message = "Match over.";
                return;
            }

            for (PkSeat& s : g.seats) {
                s.commit = 0;
                s.total = 0;
                s.folded = false;
                s.allIn = false;
                s.acted = false;
                s.inHand = !s.out;
                s.hole.clear();
                s.last = PkAction::None;
                s.shown = PkValue{};
                s.shownCards = false;
            }

            g.board.clear();
            FillDeck(g.deck);
            g.pos = 0;
            g.pot = 0;
            g.currentBet = 0;
            g.minRaise = kPkBigBlind;
            g.raiseAmount = kPkBigBlind;
            g.inRound = true;
            g.reveal = false;
            g.winners.clear();
            g.resultHand.clear();
            g.botTimer = 0.0f;
            g.street = PkStreet::Preflop;
            ++g.handNo;

            g.dealer = PkNextLive(g, g.dealer);
            if (g.dealer < 0) g.dealer = 0;

            int idx = g.dealer;
            for (int round = 0; round < 2; ++round) {
                idx = g.dealer;
                for (int i = 0; i < live; ++i) {
                    idx = PkNextLive(g, idx);
                    g.seats[(size_t)idx].hole.push_back(PkDraw(g));
                }
            }

            int smallBlind = 0;
            int bigBlind = 0;
            if (live == 2) {
                smallBlind = g.dealer;
                bigBlind = PkNextLive(g, g.dealer);
            }
            else {
                smallBlind = PkNextLive(g, g.dealer);
                bigBlind = PkNextLive(g, smallBlind);
            }

            auto postBlind = [&](int seat, int amount) {
                PkSeat& s = g.seats[(size_t)seat];
                const int pay = std::min(amount, s.stack);
                s.stack -= pay;
                s.commit += pay;
                s.total += pay;
                if (s.stack == 0) s.allIn = true;
            };

            postBlind(smallBlind, kPkSmallBlind);
            postBlind(bigBlind, kPkBigBlind);
            g.currentBet = kPkBigBlind;
            g.pot = PkSumTotals(g);
            g.message = "Hand #" + std::to_string(g.handNo) + ". Your action.";

            g.toAct = PkNextActor(g, bigBlind);
            if (g.toAct == -1) PkResolveStreetEnd(g);
        }

        static void PkDrawPlate(ImDrawList* d, const Rect& r, const char* name, int chips,
            const char* action, ImU32 actionColor, bool active, bool folded, bool winner) {
            const int alpha = folded ? 130 : 255;
            const ImU32 bg = winner ? Col(38, 84, 56, alpha)
                : (active ? Col(40, 32, 62, alpha) : Col(28, 24, 40, alpha));

            d->AddRectFilled(ImVec2(r.x, r.y), ImVec2(r.Right(), r.Bottom()), bg, 8.0f);

            ImU32 border = Col(255, 255, 255, folded ? 20 : 42);
            if (active) border = Col(196, 160, 250, 235);
            if (winner) border = Col(130, 226, 164, 255);

            d->AddRect(ImVec2(r.x, r.y), ImVec2(r.Right(), r.Bottom()), border, 8.0f, 0,
                (active || winner) ? 1.8f : 1.0f);

            TextIn(d, Rect{ r.x, r.y + 4.0f, r.w, 14.0f }, name, Col(244, 246, 250, alpha), 11.0f);

            char chipsBuf[32];
            snprintf(chipsBuf, sizeof(chipsBuf), "%d ch", chips);
            TextIn(d, Rect{ r.x, r.y + 18.0f, r.w, 12.0f }, chipsBuf, Col(240, 205, 110, alpha), 10.5f);

            if (action && action[0] != '\0') {
                const ImU32 color = folded ? Col(150, 150, 165, 170) : actionColor;
                TextIn(d, Rect{ r.x, r.y + 30.0f, r.w, 12.0f }, action, color, 9.5f);
            }
        }

        static const char* PkActionLabel(PkAction action) {
            switch (action) {
            case PkAction::Fold: return "FOLD";
            case PkAction::Check: return "CHECK";
            case PkAction::Call: return "CALL";
            case PkAction::Raise: return "RAISE";
            default: return "";
            }
        }

        static ImU32 PkActionColor(PkAction action) {
            switch (action) {
            case PkAction::Fold: return Col(235, 120, 120, 235);
            case PkAction::Raise: return Col(240, 200, 110, 235);
            case PkAction::Call:
            case PkAction::Check: return Col(140, 190, 245, 235);
            default: return Col(195, 195, 210, 235);
            }
        }

        static int PkCategoryIndex(const PkValue& v) {
            if (v.cat == 8) return v.tie[0] == 14 ? 0 : 1;

            switch (v.cat) {
            case 7: return 2;
            case 6: return 3;
            case 5: return 4;
            case 4: return 5;
            case 3: return 6;
            case 2: return 7;
            case 1: return 8;
            default: return 9;
            }
        }

        static void PkDrawHandPanel(ImDrawList* d, const Rect& panel,
            const std::vector<Card>& hole, const std::vector<Card>& board, int chips) {
            d->AddRectFilled(ImVec2(panel.x, panel.y), ImVec2(panel.Right(), panel.Bottom()),
                Col(255, 255, 255, 10), 10.0f);
            d->AddRect(ImVec2(panel.x, panel.y), ImVec2(panel.Right(), panel.Bottom()),
                Col(255, 255, 255, 26), 10.0f, 0, 1.0f);

            TextAt(d, panel.x + 10.0f, panel.y + 10.0f, "YOUR HAND", Col(150, 150, 165, 235), 10.5f);

            int mine = -1;
            if (hole.size() == 2) {
                if (board.size() >= 3) {
                    std::vector<Card> all = hole;
                    all.insert(all.end(), board.begin(), board.end());
                    mine = PkCategoryIndex(PkBestOf(all));
                }
                else {
                    mine = (hole[0].rank == hole[1].rank) ? 8 : 9;
                }
            }

            const Rect badge{ panel.x + 10.0f, panel.y + 26.0f, panel.w - 20.0f, 24.0f };
            d->AddRectFilled(ImVec2(badge.x, badge.y), ImVec2(badge.Right(), badge.Bottom()),
                Col(52, 132, 82, 210), 6.0f);
            TextIn(d, badge, mine >= 0 ? kPkHandNames[mine] : "NO HAND", Col(244, 246, 250), 9.5f);

            d->AddLine(ImVec2(panel.x + 10.0f, badge.Bottom() + 6.0f),
                ImVec2(panel.Right() - 10.0f, badge.Bottom() + 6.0f), Col(255, 255, 255, 22), 1.0f);

            const float rowH = 19.0f;
            float ry = badge.Bottom() + 12.0f;

            for (int i = 0; i < 10; ++i) {
                const bool isMine = (i == mine);
                const bool above = (mine >= 0 && i < mine);

                ImU32 color = Col(104, 104, 118, 220);
                if (isMine) color = Col(130, 226, 164, 255);
                else if (above) color = Col(235, 110, 110, 235);

                if (isMine || above) {
                    d->AddRectFilled(ImVec2(panel.x + 8.0f, ry), ImVec2(panel.Right() - 8.0f, ry + rowH - 3.0f),
                        isMine ? Col(52, 132, 82, 65) : Col(150, 55, 55, 38), 4.0f);
                }

                char num[4];
                snprintf(num, sizeof(num), "%d", i + 1);
                TextAt(d, panel.x + 12.0f, ry + 2.0f, num, color, 9.5f);
                TextAt(d, panel.x + 24.0f, ry + 2.0f, kPkHandNames[i], color, 9.5f);

                ry += rowH;
            }

            char chipsBuf[48];
            snprintf(chipsBuf, sizeof(chipsBuf), "CHIPS %d", chips);
            TextAt(d, panel.x + 10.0f, panel.Bottom() - 18.0f, chipsBuf, Col(240, 205, 110, 235), 10.5f);
        }

        static void PkDrawResultBanner(ImDrawList* d, const Rect& table, const PkState& g) {
            if (g.inRound || g.matchOver || g.handNo <= 0 || g.winners.empty()) return;

            const bool youWon = std::find(g.winners.begin(), g.winners.end(), 0) != g.winners.end();
            const bool split = g.winners.size() > 1;

            std::string title = split ? "SPLIT POT" : std::string(kPkNames[g.winners[0]]) + " WINS";
            std::string sub = g.reveal ? g.resultHand : "everyone folded";
            if (sub.empty()) sub = g.message;

            const ImU32 accent = youWon ? Col(130, 226, 164) : Col(235, 110, 110);
            const float tw = TextWidth(title.c_str(), 15.0f);
            const float sw = TextWidth(sub.c_str(), 11.0f);
            const float w = std::max(tw, sw) + 44.0f;
            const float h = 52.0f;
            const float x = table.Cx() - w * 0.5f;
            const float y = table.Cy() - h * 0.5f;

            d->AddRectFilled(ImVec2(x, y), ImVec2(x + w, y + h), Col(16, 12, 24, 242), 10.0f);
            d->AddRect(ImVec2(x, y), ImVec2(x + w, y + h), accent, 10.0f, 0, 1.5f);
            d->AddRectFilled(ImVec2(x, y), ImVec2(x + 3.0f, y + h), accent, 2.0f);

            TextAt(d, table.Cx() - tw * 0.5f, y + 10.0f, title.c_str(), accent, 15.0f);
            TextAt(d, table.Cx() - sw * 0.5f, y + 31.0f, sub.c_str(), Col(212, 208, 226, 240), 11.0f);
        }

        static void PkDrawRanking(ImDrawList* d, const Rect& area, PkState& g) {
            d->AddRectFilled(ImVec2(area.x, area.y), ImVec2(area.Right(), area.Bottom()),
                Col(8, 6, 14, 190), 10.0f);

            const float w = 330.0f;
            const float rowH = 28.0f;
            const float h = 92.0f + rowH * (float)kPkSeats;
            const float x = area.Cx() - w * 0.5f;
            const float y = area.Cy() - h * 0.5f;

            d->AddRectFilled(ImVec2(x, y), ImVec2(x + w, y + h), Col(24, 20, 34, 248), 12.0f);
            d->AddRect(ImVec2(x, y), ImVec2(x + w, y + h), Col(160, 110, 240, 200), 12.0f, 0, 2.0f);

            const float tw = TextWidth("MATCH OVER", 16.0f);
            TextAt(d, area.Cx() - tw * 0.5f, y + 14.0f, "MATCH OVER", Col(246, 246, 252), 16.0f);

            float ry = y + 46.0f;

            for (int i = 0; i < (int)g.standings.size(); ++i) {
                const int seat = g.standings[(size_t)i];
                const PkSeat& s = g.seats[(size_t)seat];
                const bool first = (i == 0);

                ImU32 color = Col(200, 200, 215, 235);
                if (seat == 0) color = Col(240, 205, 110, 255);
                if (first) color = Col(130, 226, 164, 255);
                if (s.out) color = Col(160, 128, 128, 225);

                d->AddRectFilled(ImVec2(x + 12.0f, ry), ImVec2(x + w - 12.0f, ry + rowH - 4.0f),
                    Col(255, 255, 255, 8), 6.0f);

                char place[4];
                snprintf(place, sizeof(place), "%d", i + 1);
                TextAt(d, x + 22.0f, ry + 6.0f, place, color, 11.0f);
                TextAt(d, x + 44.0f, ry + 6.0f, kPkNames[seat], color, 11.0f);

                char chipsBuf[32];
                snprintf(chipsBuf, sizeof(chipsBuf), "%d ch", s.stack);
                const float cw = TextWidth(chipsBuf, 11.0f);
                TextAt(d, x + w - 108.0f - cw, ry + 6.0f, chipsBuf, color, 11.0f);

                const char* status = first ? "WINNER" : (s.out ? "OUT" : "-");
                const float stw = TextWidth(status, 11.0f);
                const ImU32 statusColor = first ? Col(130, 226, 164)
                    : (s.out ? Col(235, 110, 110, 220) : Col(150, 150, 165, 220));
                TextAt(d, x + w - 18.0f - stw, ry + 6.0f, status, statusColor, 11.0f);

                ry += rowH;
            }

            const float bw = 160.0f;
            const Rect button{ area.Cx() - bw * 0.5f, y + h - 42.0f, bw, 30.0f };
            if (GameButton(d, button, "NEW MATCH", Col(52, 132, 82), true, "pk_newmatch")) {
                PkNewMatch(g);
            }
        }

        static void DrawPoker(const Rect& area) {
            PkState& g = PkGet();
            PkUpdate(g, ImGui::GetIO().DeltaTime);

            ImDrawList* d = ImGui::GetWindowDrawList();

            const float panelW = 146.0f;
            const float gap = 10.0f;
            const float ctrlH = 92.0f;
            const Rect table{ area.x, area.y + 4.0f, area.w - panelW - gap, area.h - ctrlH };
            const Rect panel{ table.Right() + gap, table.y, panelW, table.h };

            d->AddRectFilled(ImVec2(table.x, table.y), ImVec2(table.Right(), table.Bottom()), Col(38, 29, 54), 14.0f);
            d->AddRectFilled(ImVec2(table.x + 6.0f, table.y + 6.0f),
                ImVec2(table.Right() - 6.0f, table.Bottom() - 6.0f), Col(47, 35, 66), 11.0f);
            d->AddRect(ImVec2(table.x, table.y), ImVec2(table.Right(), table.Bottom()),
                Col(255, 255, 255, 26), 14.0f, 0, 1.5f);

            const float cardW = 40.0f;
            const float cardH = 56.0f;
            const float holeW = 30.0f;
            const float holeH = 42.0f;
            const float cx = table.Cx();

            const float commY = table.y + table.h * 0.52f;
            const float commGap = 6.0f;
            const float commTotal = cardW * 5.0f + commGap * 4.0f;
            float commX = cx - commTotal * 0.5f;

            for (int i = 0; i < 5; ++i) {
                const Rect r{ commX, commY, cardW, cardH };
                if (i < (int)g.board.size()) {
                    DrawCard(d, r, g.board[(size_t)i], false);
                }
                else {
                    d->AddRectFilled(ImVec2(r.x, r.y), ImVec2(r.Right(), r.Bottom()), Col(255, 255, 255, 12), 5.0f);
                    d->AddRect(ImVec2(r.x, r.y), ImVec2(r.Right(), r.Bottom()), Col(255, 255, 255, 30), 5.0f, 0, 1.0f);
                }
                commX += cardW + commGap;
            }

            char potBuf[24];
            snprintf(potBuf, sizeof(potBuf), "POT %d", g.pot);
            TextAt(d, table.x + 12.0f, table.y + 12.0f, potBuf, Col(240, 205, 110, 240), 12.0f);

            char handBuf[24];
            snprintf(handBuf, sizeof(handBuf), "HAND #%d", g.handNo);
            TextAt(d, table.x + 12.0f, table.y + 28.0f, handBuf, Col(170, 165, 190, 220), 10.5f);

            const float plateW = 96.0f;
            const float plateH = 44.0f;
            const Rect plateTop{ cx - plateW * 0.5f, table.y + 8.0f, plateW, plateH };
            const Rect plateLeft{ table.x + 8.0f, table.y + 92.0f, plateW, plateH };
            const Rect plateRight{ table.Right() - 8.0f - plateW, table.y + 92.0f, plateW, plateH };
            const Rect plateYou{ cx - plateW * 0.5f, table.Bottom() - 8.0f - plateH, plateW, plateH };
            const Rect plates[kPkSeats]{ plateYou, plateLeft, plateTop, plateRight };

            if (g.inRound) {
                const float bw = std::min(table.w - 70.0f, TextWidth(g.message.c_str(), 12.0f) + 26.0f);
                const Rect banner{ cx - bw * 0.5f, table.y + 106.0f, bw, 24.0f };
                d->AddRectFilled(ImVec2(banner.x, banner.y), ImVec2(banner.Right(), banner.Bottom()),
                    Col(14, 10, 22, 185), 7.0f);
                TextIn(d, banner, g.message.c_str(), Col(228, 224, 240), 12.0f);
            }

            for (int i = 0; i < kPkSeats; ++i) {
                const PkSeat& s = g.seats[(size_t)i];
                const bool active = (g.inRound && g.toAct == i);
                const bool shown = g.reveal && s.shownCards && !s.folded;
                const bool winner = shown && std::find(g.winners.begin(), g.winners.end(), i) != g.winners.end();

                const char* label = s.out ? "OUT"
                    : shown ? PkCategoryName(s.shown.cat)
                    : (s.folded ? "FOLD" : PkActionLabel(s.last));
                const ImU32 labelColor = s.out ? Col(160, 128, 128, 225)
                    : shown ? Col(240, 205, 110, 235)
                    : (s.folded ? Col(130, 130, 145, 200) : PkActionColor(s.last));

                PkDrawPlate(d, plates[i], kPkNames[i], s.stack, label, labelColor, active, s.folded || s.out, winner);

                if (s.hole.empty() || s.folded || s.out) continue;

                const float step = holeW * 0.62f;
                const float holesTotal = holeW + step * (float)(s.hole.size() - 1);
                const float holesY = (i == 0) ? (plateYou.y - 6.0f - holeH) : (plates[i].Bottom() + 6.0f);
                float hx = plates[i].Cx() - holesTotal * 0.5f;

                for (size_t k = 0; k < s.hole.size(); ++k) {
                    DrawCard(d, Rect{ hx, holesY, holeW, holeH }, s.hole[k], !shown);
                    hx += step;
                }
            }

            if (g.dealer >= 0 && g.dealer < kPkSeats) {
                const Rect& p = plates[g.dealer];
                d->AddCircleFilled(ImVec2(p.Right() - 2.0f, p.y - 2.0f), 8.0f, Col(244, 246, 250));
                TextAt(d, p.Right() - 2.0f - TextWidth("D", 10.0f) * 0.5f, p.y - 8.0f, "D",
                    Col(24, 20, 34), 10.0f);
            }

            PkDrawHandPanel(d, panel, g.seats[0].hole, g.board, g.seats[0].stack);

            if (g.matchOver) {
                PkDrawRanking(d, area, g);
                return;
            }

            PkDrawResultBanner(d, table, g);

            const float ctrlY = table.Bottom() + 8.0f;
            const float btnGap = 6.0f;
            const bool myTurn = g.inRound && g.toAct == 0;

            if (myTurn) {
                const PkSeat& me = g.seats[0];
                const int toCall = std::max(0, g.currentBet - me.commit);
                const int maxExtra = std::max(0, me.stack - toCall);
                const int minInc = std::max(kPkBigBlind, g.minRaise);

                g.raiseAmount = std::clamp(g.raiseAmount, minInc, std::max(minInc, maxExtra));

                const float minusW = 26.0f;
                const float amountW = 64.0f;
                const float plusW = 26.0f;
                const float potW = 42.0f;
                const float maxW = 42.0f;
                const float sizeTotal = minusW + amountW + plusW + potW + maxW + btnGap * 4.0f;
                float sx = cx - sizeTotal * 0.5f;

                const Rect rMinus{ sx, ctrlY, minusW, 26.0f };
                sx += minusW + btnGap;
                const Rect rAmount{ sx, ctrlY, amountW, 26.0f };
                sx += amountW + btnGap;
                const Rect rPlus{ sx, ctrlY, plusW, 26.0f };
                sx += plusW + btnGap;
                const Rect rPot{ sx, ctrlY, potW, 26.0f };
                sx += potW + btnGap;
                const Rect rMax{ sx, ctrlY, maxW, 26.0f };

                if (GameButton(d, rMinus, "-", Col(44, 40, 58), true, "pk_minus")) {
                    g.raiseAmount = std::max(minInc, g.raiseAmount - kPkBigBlind);
                }
                if (GameButton(d, rPlus, "+", Col(44, 40, 58), true, "pk_plus")) {
                    g.raiseAmount = std::min(std::max(minInc, maxExtra), g.raiseAmount + kPkBigBlind);
                }
                if (GameButton(d, rPot, "POT", Col(44, 40, 58), g.pot > 0, "pk_pot")) {
                    g.raiseAmount = std::clamp(g.pot, minInc, std::max(minInc, maxExtra));
                }
                if (GameButton(d, rMax, "MAX", Col(44, 40, 58), maxExtra > 0, "pk_max")) {
                    g.raiseAmount = std::max(minInc, maxExtra);
                }

                d->AddRectFilled(ImVec2(rAmount.x, rAmount.y), ImVec2(rAmount.Right(), rAmount.Bottom()),
                    Col(18, 16, 26), 6.0f);
                d->AddRect(ImVec2(rAmount.x, rAmount.y), ImVec2(rAmount.Right(), rAmount.Bottom()),
                    Col(255, 255, 255, 30), 6.0f, 0, 1.0f);

                char amountBuf[24];
                snprintf(amountBuf, sizeof(amountBuf), "%d", g.raiseAmount);
                TextIn(d, rAmount, amountBuf, Col(240, 205, 110), 13.0f);

                const float foldW = 84.0f;
                const float callW = 118.0f;
                const float raiseW = 138.0f;
                const float actTotal = foldW + callW + raiseW + btnGap * 2.0f;
                float ax = cx - actTotal * 0.5f;

                const Rect rFold{ ax, ctrlY + 32.0f, foldW, 32.0f };
                ax += foldW + btnGap;
                const Rect rCall{ ax, ctrlY + 32.0f, callW, 32.0f };
                ax += callW + btnGap;
                const Rect rRaise{ ax, ctrlY + 32.0f, raiseW, 32.0f };

                if (GameButton(d, rFold, "FOLD", Col(150, 55, 55), true, "pk_fold")) {
                    PkAct(g, 0, PkAction::Fold, 0);
                }

                if (toCall > 0) {
                    const std::string callLabel = "CALL " + std::to_string(std::min(toCall, me.stack));
                    if (GameButton(d, rCall, callLabel.c_str(), Col(48, 96, 170), true, "pk_call")) {
                        PkAct(g, 0, PkAction::Call, 0);
                    }
                }
                else if (GameButton(d, rCall, "CHECK", Col(48, 96, 170), true, "pk_check")) {
                    PkAct(g, 0, PkAction::Check, 0);
                }

                const bool canRaise = maxExtra >= minInc && me.stack > 0;
                const std::string raiseLabel = std::string(g.currentBet > 0 ? "RAISE " : "BET ")
                    + std::to_string(g.raiseAmount);
                if (GameButton(d, rRaise, raiseLabel.c_str(), Col(52, 132, 82), canRaise, "pk_raise")) {
                    PkAct(g, 0, PkAction::Raise, g.currentBet + g.raiseAmount);
                }
            }
            else if (!g.inRound) {
                const float bw = 160.0f;
                const Rect b{ cx - bw * 0.5f, ctrlY, bw, 34.0f };

                if (g.seats[0].stack >= kPkBigBlind) {
                    if (GameButton(d, b, "NEW HAND", Col(52, 132, 82), true, "pk_new")) {
                        PkStartHand(g);
                    }
                }
                else if (GameButton(d, b, "REBUY 1000", Col(64, 96, 180), true, "pk_rebuy")) {
                    g.seats[0].stack = 1000;
                    g.message = "Rebought. Press NEW HAND.";
                }
            }
            else {
                const float tw = TextWidth(g.message.c_str(), 12.0f);
                TextAt(d, cx - tw * 0.5f, ctrlY + 8.0f, g.message.c_str(), Col(212, 208, 226, 230), 12.0f);
            }
        }

    }

    void DrawMenu() {
        static int activeGame = 0;
        static const char* kGames[] = { "Blackjack", "Roulette", "Poker" };

        ImGui::Dummy(ImVec2(0, 2));
        Widgets::TopTab(kGames[0], &activeGame, 0);
        Widgets::TopTab(kGames[1], &activeGame, 1);
        Widgets::TopTab(kGames[2], &activeGame, 2);
        ImGui::NewLine();

        const ImVec2 linePos = ImGui::GetCursorScreenPos();
        const float lineW = ImGui::GetContentRegionAvail().x;
        ImGui::GetWindowDrawList()->AddLine(
            ImVec2(linePos.x, linePos.y - 6.0f),
            ImVec2(linePos.x + lineW, linePos.y - 6.0f),
            ImGui::GetColorU32(Style::Border), 1.0f);

        ImGui::Dummy(ImVec2(0, 8));

        const ImVec2 origin = ImGui::GetCursorScreenPos();
        const ImVec2 avail = ImGui::GetContentRegionAvail();
        const Rect area{ origin.x, origin.y, avail.x, avail.y };

        if (activeGame == 0) DrawBlackjack(area);
        else if (activeGame == 1) DrawRoulette(area);
        else DrawPoker(area);
    }

}