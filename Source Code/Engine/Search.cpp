/*
 * MissingPawn
 * Copyright (C) 2026 Kacper Wieczorek
 *
 * This file is part of MissingPawn.
 *
 * Licensed under the GNU General Public License v3 or later.
 * See LICENSE for details.
 */

#include "Engine/Search.h"

#include <algorithm>
#include <limits>
#include <chrono>
#include <cstdint>

#include "Game/GameState.h"
#include "Game/GameHistory.h"
#include "Engine/MoveOrdering.h"
#include "Engine/KillerMoves.h"
#include "Engine/HistoryHeuristic.h"
#include "Engine/TranspositionTable.h"
#include "Move/MoveGenerator.h"
#include "Move/MoveValidator.h"
#include "Rate/Evaluation.h"
#include "Others/TimeManager.h"
#include "Others/UCI/UCIOptions.h"

namespace
{
constexpr int Infinity = std::numeric_limits<int>::max() / 2;

auto searchStartTime = std::chrono::steady_clock::time_point{};
int currentIterativeDepth = 0;

// Piece values for MVV-LVA scoring
constexpr int PieceValue[]
{
    0,
    1000,   // WhitePawn (milipawns)
    3200,   // WhiteKnight
    3300,   // WhiteBishop
    5000,   // WhiteRook
    9000,   // WhiteQueen
    200000, // WhiteKing
    1000,   // BlackPawn
    3200,   // BlackKnight
    3300,   // BlackBishop
    5000,   // BlackRook
    9000,   // BlackQueen
    200000  // BlackKing
};

inline int valueOfPiece(Piece piece)
{
    if (piece == Piece::None) return 0;
    return PieceValue[static_cast<int>(piece)];
}

uint64_t transpositionKey(const Board& board)
{
    uint64_t clockHash = static_cast<uint64_t>(board.getHalfmoveClock()) +
        0x9e3779b97f4a7c15ULL;
    clockHash = (clockHash ^ (clockHash >> 30)) * 0xbf58476d1ce4e5b9ULL;
    clockHash = (clockHash ^ (clockHash >> 27)) * 0x94d049bb133111ebULL;
    clockHash ^= clockHash >> 31;
    return board.getZobristKey() ^ clockHash;
}

// Lightweight MVV-LVA score for quiescence move sorting
inline int mvvLvaScore(const Move& move)
{
    if (move.capturedPiece == Piece::None) return 0;
    int victim = valueOfPiece(move.capturedPiece);
    int attacker = valueOfPiece(move.piece);
    return victim * 100 - attacker;
}

int nonPawnMaterialCount(const Board& board, ChessColor side)
{
    const bool white = side == ChessColor::White;
    return countBits(board.getBitboard(white ? Piece::WhiteKnight : Piece::BlackKnight)) +
           countBits(board.getBitboard(white ? Piece::WhiteBishop : Piece::BlackBishop)) +
           countBits(board.getBitboard(white ? Piece::WhiteRook : Piece::BlackRook)) +
           countBits(board.getBitboard(white ? Piece::WhiteQueen : Piece::BlackQueen));
}

int scoreToTT(int score, int ply)
{
    if (score > Search::MateScore - Search::MaxPly * 10)
        return score + ply * 10;
    if (score < -Search::MateScore + Search::MaxPly * 10)
        return score - ply * 10;
    return score;
}

int scoreFromTT(int score, int ply)
{
    if (score > Search::MateScore - Search::MaxPly * 10)
        return score - ply * 10;
    if (score < -Search::MateScore + Search::MaxPly * 10)
        return score + ply * 10;
    return score;
}

bool quietMoveGivesCheck(Board& board, const Move& move)
{
    UndoInfo undo;
    board.makeMove(move, undo);
    const bool givesCheck = MoveValidator::isKingInCheck(board, board.getSideToMove());
    board.undoMove(move, undo);
    return givesCheck;
}

bool safeForNullMove(const Board& board, ChessColor side)
{
    const Piece queen = side == ChessColor::White ? Piece::WhiteQueen : Piece::BlackQueen;
    const bool hasQueen = board.getBitboard(queen) != 0;
    // Null move is unreliable in sparse minor/pawn endings: zugzwang is common
    // and passing is not a realistic option there.
    // Evaluate the material of the side that would pass; opponent material
    // alone cannot make that side safe from zugzwang.
    const bool hasRook = board.getBitboard(
        side == ChessColor::White ? Piece::WhiteRook : Piece::BlackRook) != 0;
    const int ownNonPawnMaterial = nonPawnMaterialCount(board, side);
    return hasQueen || (hasRook && ownNonPawnMaterial >= 2) || ownNonPawnMaterial >= 3;
}

// Reconstruct PV from transposition table by following bestMove chain.
// Returns true if PV was successfully reconstructed, false otherwise.
[[maybe_unused]] bool reconstructPVFromTT(Board& board, int ply, int depth)
{
    // Safety: limit PV reconstruction to avoid infinite loops
    const int maxPvNodes = depth;
    int pvNodes = 0;
    uint64_t visitedKeys[Search::MaxPly];
    int visitedCount = 0;

    // Start from the current position
    Board tempBoard = board;
    int currentPly = ply;

    while (pvNodes < maxPvNodes && currentPly < Search::MaxPly - 1)
    {
        const uint64_t key = tempBoard.getZobristKey();

        // Cycle detection
        for (int i = 0; i < visitedCount; ++i)
        {
            if (visitedKeys[i] == key)
                return false;
        }
        visitedKeys[visitedCount++] = key;

        // Probe TT for this position
        TranspositionTable::Entry* pvEntry =
            TranspositionTable::probe(transpositionKey(tempBoard));
        if (!pvEntry ||
            pvEntry->bestMove.from == Square::None)
            break;

        // Validate move is legal in current position
        MoveValidator::CheckInfo checkInfo{};
        MoveList legalMoves;
        MoveGenerator::generateMoves(tempBoard, legalMoves, checkInfo);

        bool moveLegal = false;
        for (int i = 0; i < legalMoves.size(); ++i)
        {
            if (legalMoves[i] == pvEntry->bestMove)
            {
                moveLegal = true;
                break;
            }
        }

        if (!moveLegal)
            break;

        // Store the whole reconstructed line horizontally in the row belonging
        // to the node where reconstruction started.  The search PV convention
        // is pvTable[ply][0..pvLength[ply)-1], not one move per row.
        Search::pvTable[ply][pvNodes] = pvEntry->bestMove;

        // Make the move on temp board
        UndoInfo undoInfo;
        tempBoard.makeMove(pvEntry->bestMove, undoInfo);

        // Continue to next ply
        currentPly++;
        pvNodes++;

        // If we reached a terminal node or depth 0, stop
        if (pvNodes >= depth)
            break;
    }

    // Publish only the line reconstructed for this node.  Do not assign
    // lengths to descendant rows: those rows were not populated by this
    // routine and the caller expects the PV to be contiguous in one row.
    Search::pvLength[ply] = pvNodes;
    for (int i = pvNodes; i < Search::MaxPly; ++i)
        Search::pvTable[ply][i] = Move{};

    return pvNodes > 0;
}
}

// PV table definition
Move Search::pvTable[MaxPly][MaxPly];
int Search::pvLength[MaxPly];

// PV z ostatniej w pełni ukończonej iteracji IDDFS
Move Search::completedPvTable[MaxPly][MaxPly];
int Search::completedPvLength[MaxPly];

std::vector<uint64_t> Search::repetitionHistory;
std::vector<uint64_t> Search::repetitionPath;

bool Search::ponderEnabled = false;

void Search::initTranspositionTable(size_t sizeMB)
{
    TranspositionTable::initialize(sizeMB);
}

void Search::clearTranspositionTable()
{
    TranspositionTable::clear();
}

// RAII guard zapewniający zdjęcie pozycji ze ścieżki przy wyjściu
// z węzła (niezależnie od tego, którędy następuje return).
namespace
{
struct NodeRepGuard
{
    uint64_t key;
    explicit NodeRepGuard(uint64_t k) : key(k) {}
    ~NodeRepGuard() { Search::exitNode(key); }
};
}

bool Search::enterNode(uint64_t zobristKey)
{
    int previousOccurrences = 0;

    // Count positions already visited on this branch.
    for (const uint64_t key : repetitionPath)
    {
        if (key == zobristKey)
            ++previousOccurrences;
    }

    // Also include positions played before the current search root.
    for (const uint64_t key : repetitionHistory)
    {
        if (key == zobristKey)
            ++previousOccurrences;
    }

    // The two previous occurrences plus this node make a threefold repetition.
    if (previousOccurrences >= 2)
    {
        return true;
    }

    // Nie znaleziono powtórzenia - dodaj pozycję do ścieżki i kontynuuj.
    repetitionPath.push_back(zobristKey);
    return false;
}

void Search::exitNode(uint64_t zobristKey)
{
    if (!repetitionPath.empty() && repetitionPath.back() == zobristKey)
    {
        repetitionPath.pop_back();
    }
}

void Search::setPonder(bool enabled)
{
    ponderEnabled = enabled;
}

bool Search::isPondering()
{
    return ponderEnabled;
}

bool Search::shouldStopSearch()
{
    // TimeManager ignores wall-clock limits while pondering, but it still
    // observes an explicit stop request. Always call it so `stop` can end a
    // ponder search before `ponderhit` arrives.
    return TimeManager::shouldStop();
}

Move Search::findBestMove(Board& board, int depth)
{
    static const InfoCallback noOutput = [](const SearchInfo&) {};
    return findBestMove(board, depth, noOutput);
}

Move Search::findBestMove(
    Board& board,
    int depth,
    InfoCallback callback,
    std::function<void()> startedCallback,
    const std::vector<Move>& allowedRootMoves)
{
    if (!callback)
        callback = [](const SearchInfo&) {};

    searchStartTime = std::chrono::steady_clock::now();
    TimeManager::resetNodeCount();
    TimeManager::resetTimeCheckCounter();
    TimeManager::start();
    if (startedCallback)
        startedCallback();

    // Initialize evaluation for this position
    board.recomputeEval();

    // Initialize Transposition Table (only once per search session)
    static bool ttInitialized = false;
    if (!ttInitialized)
    {
        int hashMB = UCIOptions::getIntOption("Hash");
        if (hashMB < 1) hashMB = 1;
        if (hashMB > 4096) hashMB = 4096;
        TranspositionTable::initialize(static_cast<size_t>(hashMB));
        ttInitialized = true;
    }
    TranspositionTable::newSearch();

    Move bestMove;
    Move completedBestMove;
    int completedDepth = 0;
    int completedScore = 0;
    bool completedScoreAvailable = false;

    const auto publish = [&](bool finished, int reportDepth, int score,
                             bool scoreAvailable, const Move* pv,
                             int pvLength)
    {
        SearchInfo info;
        info.bestMove = bestMove;
        info.depth = reportDepth;
        info.score = score;
        info.scoreAvailable = scoreAvailable;
        info.nodes = TimeManager::getNodesSearched();
        info.elapsedMilliseconds =
            std::chrono::duration_cast<std::chrono::milliseconds>(
                std::chrono::steady_clock::now() - searchStartTime).count();
        info.finished = finished;
        for (int i = 0; i < pvLength; ++i)
        {
            if (pv[i].from == Square::None)
                break;
            info.principalVariation.push_back(pv[i]);
        }
        callback(info);
    };


    // Keep past game positions separate from the current root, which is the
    // first position on the search path.
    repetitionHistory = GameHistory::getPositions();
    repetitionPath.clear();
    const uint64_t rootKey = board.getZobristKey();
    const uint64_t rootTTKey = transpositionKey(board);
    if (repetitionHistory.empty() || repetitionHistory.back() != rootKey)
    {
        repetitionHistory.push_back(rootKey);
    }
    repetitionHistory.pop_back();
    repetitionPath.push_back(rootKey);

    MoveList rootMoves;
    const MoveValidator::CheckInfo pseudoInfo{};
    MoveGenerator::generateMoves(board, rootMoves, pseudoInfo);
    if (!allowedRootMoves.empty())
    {
        MoveList filteredMoves;
        for (const Move& move : rootMoves)
            if (std::find(allowedRootMoves.begin(), allowedRootMoves.end(), move) !=
                allowedRootMoves.end())
                filteredMoves.add(move);
        rootMoves = filteredMoves;
    }

    // Reguła 50 ruchów jest terminalna także w korzeniu wyszukiwania.
    // Nie pozwalaj, aby szybka ścieżka (np. jedyny legalny ruch) ominęła
    // remis i zwróciła ocenę materiałową.
    if (rootMoves.size() == 0)
    {
        const bool inCheck =
            MoveValidator::isKingInCheck(board, board.getSideToMove());
        publish(true, 0, inCheck ? -MateScore : 0, inCheck, nullptr, 0);
        return Move{};
    }

    if (board.getHalfmoveClock() >= 100)
    {
        bestMove = rootMoves[0];
        publish(true, 0, 0, true, nullptr, 0);
        return bestMove;
    }
    
    if (rootMoves.size() == 1)
    {
        // Tylko jeden legalny ruch - zagraj go od razu.
        bestMove = rootMoves[0];
        publish(true, 0, 0, false, nullptr, 0);
        return bestMove;
    }

    // Bez pełnej iteracji (np. przy bardzo krótkim movetime) zwracamy
    // przynajmniej legalny ruch, nigdy pusty ani częściowo oceniony wariant.
    bestMove = rootMoves[0];

    // Mat w 1: jeśli któryś ruch daje pozycję bez legalnych ruchów
    // przeciwnika w szachu, zagraj go natychmiast.
    for (int i = 0; i < rootMoves.size(); ++i)
    {
        if (shouldStopSearch())
            break;

        const Move& move = rootMoves[i];
        UndoInfo undoInfo;
        board.makeMove(move, undoInfo);

        MoveList oppMoves;
        if (shouldStopSearch())
        {
            board.undoMove(move, undoInfo);
            break;
        }
        MoveGenerator::generateMoves(board, oppMoves, pseudoInfo);
        const bool oppInCheck =
            MoveValidator::isKingInCheck(board, board.getSideToMove());

        board.undoMove(move, undoInfo);

        if (oppMoves.size() == 0 && oppInCheck)
        {
            bestMove = move;
            publish(true, 1, MateScore - 10, true, &move, 1);
            return bestMove;
        }
    }

    if (rootMoves.size() == 1 && allowedRootMoves.empty())
    {
        bestMove = rootMoves[0];
        publish(true, 0, 0, false, nullptr, 0);
        return bestMove;
    }

    //--------------------------------------------------
    // Iterative Deepening
    //--------------------------------------------------

    // Probe root position in TT for best move
    Move ttRootMove = Move{};
    if (auto* rootEntry = TranspositionTable::probe(rootTTKey))
    {
        ttRootMove = rootEntry->bestMove;
    }

    for (int currentDepth = 1; currentDepth <= depth; currentDepth++)
    {
        currentIterativeDepth = currentDepth;

        // Clear PV table for this depth
        for (int i = 0; i < MaxPly; i++)
        {
            pvLength[i] = 0;
        }

        // Legalne ruchy korzenia nie zmieniają się między iteracjami; zmienia się
        // wyłącznie ich kolejność. Reuse listy oszczędza kosztowną generację i
        // filtrowanie make/unmake na każdej głębokości.
        MoveList& moves = rootMoves;

        // Posortuj root z TT move (jeśli istnieje).
        // To utrzymuje stabilność, ale nie blokuje silnika - jeśli inny ruch
        // okaże się lepszy, zostanie wybrany (bo przeszukujemy wszystkie ruchy).
        MoveOrdering::sortMoves(board, moves, currentDepth, 0, ttRootMove);

        if (moves.size() == 0)
        {
            break;
        }

        int bestScore = -Infinity;
        int alpha = -Infinity;
        int beta = Infinity;

        for (int index = 0; index < moves.size(); ++index)
        {
            bool stop = shouldStopSearch();
            if (stop)
            {
                break;
            }

            const Move& move = moves[index];
            UndoInfo undoInfo;
            board.makeMove(move, undoInfo);
            TimeManager::incrementNodeCount();

            int score;

            if (index == 0)
            {
                // Pierwszy ruch (np. poprzedni bestMove) - pełne okno
                score = -negamax(board, currentDepth - 1, -beta, -alpha, 1);
            }
            else
            {
                // Zwężone okno (PVS) - szybkie odrzucenie słabszych ruchów
                score = -negamax(board, currentDepth - 1, -alpha - 1, -alpha, 1);

                // Jeśli wynik mieści się w oknie, przeszukaj pełne okno (re-search)
                if (score > alpha && score < beta)
                {
                    score = -negamax(board, currentDepth - 1, -beta, -alpha, 1);
                }
            }

            board.undoMove(move, undoInfo);

            if (score > bestScore)
            {
                bestScore = score;
                bestMove = move;

                // Store PV at root: bestMove + PV from child
                pvTable[0][0] = bestMove;
                const int childLength = std::max(0, std::min(pvLength[1], MaxPly - 1));
                for (int i = 0; i < childLength && i + 1 < MaxPly; ++i)
                {
                    pvTable[0][i + 1] = pvTable[1][i];
                }
                pvLength[0] = 1 + childLength;
            }

            alpha = std::max(alpha, score);
        }

        // Jeśli czas minął, zakończ iteracyjne pogłębianie
        if (shouldStopSearch())
        {
            break;
        }

        //--------------------------------------------------
        // Iteracja ukończona w pełni - skopiuj PV do completedPvTable
        //--------------------------------------------------
        for (int i = 0; i < MaxPly; i++)
        {
            completedPvLength[i] = pvLength[i];
            for (int j = 0; j < pvLength[i]; j++)
            {
                completedPvTable[i][j] = pvTable[i][j];
            }
        }

        completedBestMove = bestMove;
        completedDepth = currentDepth;
        completedScore = bestScore;
        completedScoreAvailable = true;

        // The root is searched outside negamax, so publish its completed
        // result explicitly. This makes the root TT move useful on the next
        // iterative search without storing interrupted iterations.
        TranspositionTable::store(
            rootTTKey,
            currentDepth,
            scoreToTT(bestScore, 0),
            TranspositionTable::NodeType::Exact,
            bestMove);

        publish(false, currentDepth, bestScore, true, pvTable[0],
                std::min(pvLength[0], currentDepth));
    }

    // Wynik przerwanej iteracji nie jest wiarygodny. Zachowujemy wyłącznie
    // ruch z ostatniej w całości przeanalizowanej głębokości.
    if (completedBestMove.from != Square::None)
    {
        bestMove = completedBestMove;
        currentIterativeDepth = completedDepth;
    }

    // Store in history (używamy głębokości ostatniej ukończonej iteracji)
    if (bestMove.from != Square::None)
    {
        HistoryHeuristic::add(
            board.getSideToMove(),
            bestMove,
            currentIterativeDepth);
    }

    publish(true, completedDepth, completedScore, completedScoreAvailable,
            completedPvTable[0],
            completedDepth > 0 ? completedPvLength[0] : 0);

    return bestMove;
}

int Search::quiesce(Board& board, int alpha, int beta, int ply)
{
    // QSearch may receive one extra ply from recapture extension. Never use an
    // out-of-range PV row; at the hard limit, return a static evaluation.
    if (ply >= MaxPly)
    {
        int score = Evaluation::evaluate(board);
        return board.getSideToMove() == ChessColor::Black ? -score : score;
    }

    const int originalAlpha = alpha;
    const int originalBeta = beta;
    TimeManager::incrementNodeCount();

    if (shouldStopSearch())
    {
        return 0;
    }

    const uint64_t nodeKey = board.getZobristKey();
    const uint64_t nodeTTKey = transpositionKey(board);
    bool needExit = false;

    if (repetitionPath.empty() || repetitionPath.back() != nodeKey)
    {
        if (enterNode(nodeKey))
        {
            return 0;
        }
        needExit = true;
    }
    struct QRepGuard {
        uint64_t k;
        bool active;
        ~QRepGuard() { if (active) Search::exitNode(k); }
    } qGuard{nodeKey, needExit};

    pvLength[ply] = 0;
    const bool inCheck = MoveValidator::isKingInCheck(board, board.getSideToMove());
    const MoveValidator::CheckInfo pseudoInfo{};
    MoveList moves;

    if (inCheck)
    {
        MoveGenerator::generateMoves(board, moves, pseudoInfo);
        if (moves.size() == 0)
        {
            return -MateScore + ply * 10;
        }

        if (board.getHalfmoveClock() >= 100)
        {
            return 0;
        }
    }
    else
    {
        if (board.getHalfmoveClock() >= 100)
        {
            return 0;
        }

        MoveGenerator::generateLegalCaptures(board, moves, pseudoInfo);
        if (moves.size() == 0)
        {
            MoveList legalMoves;
            MoveGenerator::generateMoves(board, legalMoves, pseudoInfo);
            if (legalMoves.size() == 0)
            {
                return 0;
            }
        }
    }

    //--------------------------------------------------
    // Transposition Table probe in quiescence
    //--------------------------------------------------
    TranspositionTable::Entry* ttEntry = TranspositionTable::probe(nodeTTKey);
    Move ttMove{};

    // Qsearch may be entered more than once for the same ply during a
    // PVS/LMR re-search, so start with a clean PV row.
    if (ttEntry && ttEntry->depth == 0)
    {
        ttMove = ttEntry->bestMove;
        int ttScore = scoreFromTT(ttEntry->score, ply);

        // Use TT score for bound updates only. Don't return exact score
        // immediately because quiescence TT entries don't store bestMove
        // (they use Move{}), which would break PV reconstruction.
        if (ttEntry->type == TranspositionTable::NodeType::LowerBound)
        {
            alpha = std::max(alpha, ttScore);
        }
        else if (ttEntry->type == TranspositionTable::NodeType::UpperBound)
        {
            beta = std::min(beta, ttScore);
        }
        // For Exact entries in quiescence, we update both bounds but
        // continue searching to build PV if needed.

        if (alpha >= beta)
        {
            return ttScore;
        }
    }

    // SEE i delta pruning są liczone tylko dla konkretnych bić poniżej;
    // nie wykonuj dodatkowej, pełnej oceny taktycznej na każdym q-node.
    MoveOrdering::sortMoves(board, moves, 0, ply, ttMove, 0, 24);

    // W szachu nie można zastosować stand-pat: trzeba rozpatrzyć
    // wszystkie legalne odpowiedzi na szacha. Jeśli nie ma ruchów,
    // to jest mat (zwracamy dużą ujemną wartość z perspektywy
    // strony do ruchu).
    int standPat = 0;

    if (inCheck)
    {
        // Brak ruchów w szachu jest matem; przypadek pustej listy został
        // obsłużony wyżej, więc tutaj zawsze istnieje legalna odpowiedź.
    }
    else
    {
        standPat = board.getSideToMove() == ChessColor::White ? board.getEvalScore() : -board.getEvalScore();

        if (standPat >= beta)
        {
            return beta;
        }

        if (standPat > alpha)
        {
            alpha = standPat;
        }
    }

    bool completed = true;
    for (int i = 0; i < moves.size(); i++)
    {
        if (shouldStopSearch())
        {
            completed = false;
            break;
        }

        const Move& move = moves[i];

        // Delta pruning: disable in-check as above and never prune promotions,
        // since the promotion gain is not represented by capturedPiece.
        int pieceValue = 0;
        switch (move.capturedPiece)
        {
        case Piece::WhitePawn:   case Piece::BlackPawn:   pieceValue = 1000;  break;
        case Piece::WhiteKnight: case Piece::BlackKnight: pieceValue = 3200;  break;
        case Piece::WhiteBishop: case Piece::BlackBishop: pieceValue = 3300;  break;
        case Piece::WhiteRook:   case Piece::BlackRook:   pieceValue = 5000;  break;
        case Piece::WhiteQueen:  case Piece::BlackQueen:  pieceValue = 9000;  break;
        default: pieceValue = 0; break;
        }

        // Delta margins are expressed in milipawns. Promotions are forcing
        // tactical moves whose material gain is not reflected in pieceValue.
        const bool isPromotion = move.flag >= MoveFlag::PromotionKnight &&
            move.flag <= MoveFlag::PromotionCaptureQueen;
        const int deltaMargin = std::max(2000 - std::min(ply, 12) * 120, 500);

        // Keep major-piece captures and all promotions in the qsearch tree.
        if (!inCheck && !isPromotion && pieceValue < 5000 &&
            standPat + pieceValue + deltaMargin < alpha)
        {
            continue;
        }

        // SEE must describe the exchange in the parent position.  Keep it
        // before makeMove; after the move the victim is no longer on `to`.
        const int seeScore = (!inCheck && move.capturedPiece != Piece::None)
            ? MoveValidator::see(board, move) : 0;

        // SEE pruning: -1000 MP still allows protected tactical follow-ups.
        if (!inCheck && move.capturedPiece != Piece::None && seeScore < -1000)
        {
            continue;
        }

        UndoInfo undoInfo;
        board.makeMove(move, undoInfo);

        // Recaptures are already part of the capture continuation searched by
        // QSearch. Do not fake an extra ply here: PV rows represent real game
        // plies, and skipping a row corrupts PV reconstruction after a recapture.
        const int childPly = ply + 1;
        const int score = -quiesce(board, -beta, -alpha, childPly);

        board.undoMove(move, undoInfo);

        if (shouldStopSearch())
        {
            completed = false;
            break;
        }

        if (score > alpha)
        {
            pvTable[ply][0] = move;
            if (childPly < MaxPly)
            {
                const int childLength = std::max(
                    0, std::min(pvLength[childPly], MaxPly - childPly));
                for (int j = 0; j < childLength && j + 1 < MaxPly - ply; ++j)
                {
                    pvTable[ply][j + 1] = pvTable[childPly][j];
                }
                pvLength[ply] = 1 + std::min(childLength, MaxPly - ply - 1);
            }
            else
            {
                pvLength[ply] = 1;
            }
            alpha = score;

            if (alpha >= beta)
            {
                break;
            }
        }
    }

    //--------------------------------------------------
    // Transposition Table store in quiescence. Never cache a partial result
    // after a time/node-limit interruption.
    //--------------------------------------------------
    if (!completed)
        return alpha;

    TranspositionTable::NodeType ttType;
    int storeScore = alpha;

    if (alpha >= originalBeta)
    {
        ttType = TranspositionTable::NodeType::LowerBound;
    }
    else if (alpha <= originalAlpha)
    {
        ttType = TranspositionTable::NodeType::UpperBound;
    }
    else
    {
        ttType = TranspositionTable::NodeType::Exact;
    }

    TranspositionTable::store(
        nodeTTKey, 0, scoreToTT(storeScore, ply), ttType, Move{});

    return alpha;
}

int Search::negamax(Board& board, int depth, int alpha, int beta, int ply)
{
    const int originalAlpha = alpha;
    const int originalBeta = beta;
    // MaxPly safety check
    if (ply >= MaxPly - 1)
    {
        const int score = board.getEvalScore();
        return board.getSideToMove() == ChessColor::White ? score : -score;
    }

    TimeManager::incrementNodeCount();

    // Initialize PV for this node
    pvLength[ply] = 0;

    if (shouldStopSearch())
    {
        return 0;
    }

    const uint64_t nodeKey = board.getZobristKey();
    const uint64_t nodeTTKey = transpositionKey(board);

    // Powtórzenie na ścieżce searchu (lub w historii gry) - remis.
    if (enterNode(nodeKey))
    {
        return 0;
    }
    NodeRepGuard repGuard(nodeKey);

    // A checkmate takes precedence over a draw claim at the 50-move limit.
    if (board.getHalfmoveClock() >= 100)
    {
        if (MoveValidator::isKingInCheck(board, board.getSideToMove()))
        {
            const MoveValidator::CheckInfo pseudoInfo{};
            MoveList evasions;
            MoveGenerator::generateMoves(board, evasions, pseudoInfo);
            if (evasions.size() == 0)
            {
                return -MateScore + ply * 10;
            }
        }
        return 0;
    }

    //--------------------------------------------------
    // Transposition Table probe
    //--------------------------------------------------
    TranspositionTable::Entry* ttEntry = TranspositionTable::probe(nodeTTKey);
    Move ttMove = Move{};

    // Determine if this is a PV node based on original window.
    // Must be done BEFORE TT bound updates, because bounds can narrow
    // the window and incorrectly make a PV node look like a cut node.
    const bool pvNode = (beta - alpha > 1);

    if (ttEntry)
    {
        ttMove = ttEntry->bestMove;
        if (ttEntry->depth >= depth)
        {
            int ttScore = scoreFromTT(ttEntry->score, ply);
            // The TT key includes the halfmove clock, so this bound belongs
            // to the same rule-50 context as the current position.
            if (ttEntry->type == TranspositionTable::NodeType::Exact)
            {
                // An exact TT score is sufficient for a cut node, but a PV
                // node must search its moves to build a fresh principal line.
                // Don't try to reconstruct PV from TT at PV nodes - child
                // positions haven't been searched at this depth yet.
                if (!pvNode)
                {
                    return ttScore;
                }
                // PV node: use TT move for ordering (via ttMove), but search to build PV.
            }
            else if (!pvNode && ttEntry->type == TranspositionTable::NodeType::LowerBound)
            {
                alpha = std::max(alpha, ttScore);
            }
            else if (!pvNode && ttEntry->type == TranspositionTable::NodeType::UpperBound)
            {
                beta = std::min(beta, ttScore);
            }

            // Bounds from TT may narrow a zero-window node, but must not
            // narrow a PV node.  Doing so can turn its children into
            // non-PV searches and leave the copied PV shorter than depth.
            if (!pvNode && alpha >= beta)
            {
                return ttScore;
            }
        }
    }

    //--------------------------------------------------
    // Generate moves once (reused for terminal detection and search)
    //--------------------------------------------------

    const MoveValidator::CheckInfo pseudoInfo{};

    MoveList moves;
    MoveGenerator::generateMoves(board, moves, pseudoInfo);

    // Verify ttMove is legal/pseudo-legal in this position
    if (ttMove.from != Square::None)
    {
        bool ttMoveValid = false;
        for (int i = 0; i < moves.size(); ++i)
        {
            if (moves[i] == ttMove)
            {
                ttMoveValid = true;
                break;
            }
        }
        if (!ttMoveValid)
        {
            ttMove = Move{};
        }
    }

    // Brak legalnych ruchów jest terminalny również wtedy, gdy pozycja jest
    // patem. Nie wolno używać wartości 0 jako jedynego sygnału z
    // terminalScore(), ponieważ 0 oznacza zarówno pat/remis, jak i pozycję
    // nieterminalną. W przeciwnym razie pusta lista przechodzi do pętli
    // wyszukiwania, zostawia bestScore == -Infinity i może zostać omyłkowo
    // zinterpretowana jako bardzo odległy mat.
    if (moves.size() == 0)
    {
        return terminalScore(board, moves, ply);
    }

    // Sprawdź zegar osobno, aby po 100 półruchach nie przejść do quiescence,
    // które mogłoby zwrócić niezerową ocenę materiału.



    //--------------------------------------------------
    // Quiescence search at leaf nodes
    //--------------------------------------------------

    if (depth == 0)
    {
        int score = quiesce(board, alpha, beta, ply);
        return score;
    }

    //--------------------------------------------------
    // Null move pruning
    //--------------------------------------------------

    if (!pvNode && depth >= 3 && ply > 0 &&
        board.getHalfmoveClock() + depth < 100 &&
        !MoveValidator::isKingInCheck(board, board.getSideToMove()) &&
        safeForNullMove(board, board.getSideToMove()))
    {
        UndoInfo nullUndo;
        board.makeNullMove(nullUndo);

        // Adaptive reduction: głębsze i bardziej stabilne pozycje mogą użyć
        // większego R, ale ograniczamy je, aby nie osłabić wyszukiwania.
        const int R = std::min(4, 2 + depth / 6);
        int nullScore = -negamax(board, depth - 1 - R, -beta, -beta + 1, ply + 1);

        board.undoNullMove(nullUndo);

        if (shouldStopSearch())
        {
            return 0;
        }

        if (nullScore >= beta)
        {
            // Null move can overestimate positions where passing is almost
            // zugzwang-like.  At larger depths, verify the cutoff with a
            // second reduced search after restoring the original position.
            if (depth >= 8)
            {
                const int verificationDepth = std::max(1, depth - 1 - R - 1);
            // Search this same position at the same ply, without counting it
            // a second time as a repetition. Restore the path on every exit.
            if (!repetitionPath.empty() && repetitionPath.back() == nodeKey)
                repetitionPath.pop_back();
            int verificationScore;
            {
                struct VerificationPathGuard
                {
                    uint64_t key;
                    ~VerificationPathGuard() { Search::repetitionPath.push_back(key); }
                } pathGuard{nodeKey};
                verificationScore = negamax(
                    board, verificationDepth, -beta, -beta + 1, ply);
            }
                if (shouldStopSearch())
                {
                    return 0;
                }
                if (verificationScore >= beta)
                {
                    return beta;
                }
            }
            else
            {
                return beta;
            }
        }
    }

    // Guarantee a valid TT move is searched first even when it falls outside
    // the ordinary partial-sort prefix.
    // Explicitly promote the verified TT move before partial sorting.
    if (ttMove.from != Square::None)
    {
        for (int i = 0; i < moves.size(); ++i)
        {
            if (moves[i] == ttMove)
            {
                for (int j = i; j > 0; --j)
                    moves[j] = moves[j - 1];
                moves[0] = ttMove;
                break;
            }
        }
    }
    MoveOrdering::sortMoves(board, moves, depth, ply, ttMove, 0, 32);

    // Safe frontier pruning: at depth one, a quiet move that cannot raise the
    // static score above alpha is very unlikely to improve a non-PV node.
    // Never apply it in check or to forcing moves (captures/promotions/castling).
    const bool inCheck = MoveValidator::isKingInCheck(board, board.getSideToMove());
    const int staticScore = inCheck ? 0 :
        (board.getSideToMove() == ChessColor::White ? board.getEvalScore() : -board.getEvalScore());
    const bool useFutility = !pvNode && !inCheck && depth == 1;
    constexpr int FutilityMargin = 1200;

    Move bestMove;
    int bestScore = -Infinity;
    MoveList quietTried;
    const ChessColor searchSide = board.getSideToMove();
    bool completed = true;

    for (int index = 0; index < moves.size(); ++index)
    {
        // Jeśli czas minął, przerwij natychmiast — nie przeszukuj już
        // pozostałych ruchów na tym poziomie (szybkie zatrzymanie).
        if (shouldStopSearch())
        {
            completed = false;
            break;
        }

        const Move& move = moves[index];

        if (useFutility && index > 0 && move.capturedPiece == Piece::None &&
            !quietMoveGivesCheck(board, move) && move.flag != MoveFlag::KingCastle &&
            move.flag != MoveFlag::QueenCastle &&
            !(move.flag >= MoveFlag::PromotionKnight &&
              move.flag <= MoveFlag::PromotionCaptureQueen) &&
            staticScore + FutilityMargin <= alpha)
        {
            continue;
        }

        // LMR: redukcja rośnie z głębokością i numerem ruchu, ale maleje dla
        // ruchów z dobrą historią. Ruchy forcing są wyłączone poniżej.
        bool doReduction = false;
        int reduction = 0;
        const int historyScore = HistoryHeuristic::get(board.getSideToMove(), move);
        const bool isKiller = KillerMoves::score(ply, move) > 0;
        const bool highQuality = index < 6 || historyScore >= 100 || isKiller;

        if (index >= 3 && depth >= 3 && !highQuality &&
            move.capturedPiece == Piece::None &&
            move.flag != MoveFlag::KingCastle &&
            move.flag != MoveFlag::QueenCastle &&
            !(move.flag >= MoveFlag::PromotionKnight &&
              move.flag <= MoveFlag::PromotionCaptureQueen))
        {
            doReduction = true;
            reduction = 1;
            if (depth >= 6 && index >= 8) ++reduction;
            if (depth >= 10 && index >= 16) ++reduction;
            if (depth <= 5 && index >= 12) ++reduction;
            if (historyScore < -200) ++reduction;
            if (historyScore > 300) --reduction;
            reduction = std::max(1, std::min(reduction, depth - 2));
        }

        UndoInfo undoInfo;
        board.makeMove(move, undoInfo);

        // LMR is based on the move and child position, not on the net tactical
        // score of the parent (which can cancel to zero).
        const bool givesCheck = MoveValidator::isKingInCheck(board, board.getSideToMove());
        if (givesCheck)
        {
            doReduction = false;
        }
        // A small, capped check extension keeps forcing lines visible without
        // allowing repeated checks to grow the tree without bound.
        const int childDepth = depth - 1 + (givesCheck && ply < 8 ? 1 : 0);

        int score;

        if (index == 0)
        {
            // Pierwszy ruch (PV move) - pełne okno search
            score = -negamax(board, childDepth, -beta, -alpha, ply + 1);
        }
        else
        {
            if (doReduction)
            {
                score = -negamax(board, std::max(0, childDepth - reduction), -alpha - 1, -alpha, ply + 1);

                if (score > alpha)
                {
                    score = -negamax(board, childDepth, -alpha - 1, -alpha, ply + 1);
                }
            }
            else
            {
                score = -negamax(board, childDepth, -alpha - 1, -alpha, ply + 1);
            }

            // Re-search z pełnym oknem tylko dla kolejnych ruchów (index > 0) gdy poprawiły alpha
            if (score > alpha && score < beta)
            {
                score = -negamax(board, childDepth, -beta, -alpha, ply + 1);
            }
        }

        board.undoMove(move, undoInfo);

        if (shouldStopSearch())
        {
            completed = false;
            break;
        }

        // Verification search: if we captured a high-value piece (rook/queen)
        // but the score failed low, re-search with +1 depth to verify
        // there isn't a tactical refutation we missed at reduced depth.
        // Skip when time is critical to avoid time trouble.
        if (move.capturedPiece != Piece::None && score <= alpha && !TimeManager::shouldStop())
        {
            int victimValue = 0;
            switch (move.capturedPiece)
            {
            case Piece::WhiteRook:   case Piece::BlackRook:   victimValue = 5000; break;
            case Piece::WhiteQueen:  case Piece::BlackQueen:  victimValue = 9000; break;
            default: victimValue = 0; break;
            }

            // Only verify at sufficient depth (>=4) and for rook/queen
            if (victimValue >= 5000 && depth >= 4)
            {
                UndoInfo verifyUndo;
                board.makeMove(move, verifyUndo);
                int verifyScore = -negamax(board, depth, -beta, -alpha, ply + 1);
                board.undoMove(move, verifyUndo);
                score = verifyScore;
                if (shouldStopSearch())
                {
                    completed = false;
                    break;
                }
            }
        }

        const bool quietMove = move.capturedPiece == Piece::None &&
            move.flag != MoveFlag::KingCastle &&
            move.flag != MoveFlag::QueenCastle &&
            !(move.flag >= MoveFlag::PromotionKnight &&
              move.flag <= MoveFlag::PromotionCaptureQueen);
        if (quietMove)
            quietTried.add(move);

        if (score > bestScore)
        {
            bestScore = score;
            bestMove = move;

            // Update PV: this move + PV from child
            if (ply < MaxPly - 1)
            {
                pvTable[ply][0] = move;
                const int childPly = ply + 1;
                const int childLength = std::max(
                    0, std::min(pvLength[childPly], MaxPly - childPly));
                for (int i = 0; i < childLength && i + 1 < MaxPly - ply; ++i)
                {
                    pvTable[ply][1 + i] = pvTable[childPly][i];
                }
                pvLength[ply] = 1 + std::min(childLength, MaxPly - ply - 1);
            }
        }

        alpha = std::max(alpha, score);

        if (alpha >= beta)
        {
            // Store killer moves
            if (move.capturedPiece == Piece::None &&
                move.flag != MoveFlag::KingCastle &&
                move.flag != MoveFlag::QueenCastle &&
                !(move.flag >= MoveFlag::PromotionKnight &&
                  move.flag <= MoveFlag::PromotionCaptureQueen))
            {
                KillerMoves::add(ply, move);
                HistoryHeuristic::add(searchSide, move, depth);
                for (int i = 0; i + 1 < quietTried.size(); ++i)
                    HistoryHeuristic::penalize(searchSide, quietTried[i], depth);
            }

            break;
        }
    }

    //--------------------------------------------------
    // Transposition Table store. Partial searches must not enter the TT.
    //--------------------------------------------------
    if (!completed)
        return bestScore;

    TranspositionTable::NodeType ttType;
    int storeScore = bestScore;

    if (bestScore <= originalAlpha)
    {
        ttType = TranspositionTable::NodeType::UpperBound;
    }
    else if (bestScore >= originalBeta)
    {
        ttType = TranspositionTable::NodeType::LowerBound;
    }
    else
    {
        ttType = TranspositionTable::NodeType::Exact;
    }

    TranspositionTable::store(
        nodeTTKey, depth, scoreToTT(storeScore, ply), ttType, bestMove);

    return bestScore;
}

int Search::terminalScore(
    const Board& board,
    const MoveList& moves,
    int ply)
{
    // Brak legalnych ruchów (lista jest legalna, więc jej pustka oznacza
    // dokładnie mat albo pat).
    if (moves.size() == 0)
    {
        const bool inCheck =
            MoveValidator::isKingInCheck(board, board.getSideToMove());

        if (inCheck)
        {
            // Mat: strona do ruchu jest zamatowana. Każdy półruch do mata
            // Mat w 1 ma wartość bazową 300000; każdy kolejny półruch
            // do mata obniża ją o 10 punktów.
            return -MateScore + ply * 10;
        }

        // Pat.
        return 0;
    }

    // Zasada 50 ruchów.
    if (board.getHalfmoveClock() >= 100)
    {
        return 0;
    }

    return 0;
}
