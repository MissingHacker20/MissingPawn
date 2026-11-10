/*
 * MissingPawn
 * Copyright (C) 2026 Kacper Wieczorek
 *
 * This file is part of MissingPawn.
 *
 * Licensed under the GNU General Public License v3 or later.
 * See LICENSE for details.
 */

#include "Game/Zobrist.h"

#include "Foundation/Board.h"
#include "Foundation/Piece.h"
#include "Move/AttackTables.h"

#include <mutex>

namespace Zobrist
{
// Prekomputowane tablice Zobrist
// zobristPiece[piece][square]
// piece: 0 = None, 1..12 = biały/czarny pion..król
uint64_t zobristPiece[13][64];
uint64_t zobristSide[2];
uint64_t zobristCastling[16];
uint64_t zobristEnPassant[64];

// Deterministyczny generator liczb pseudolosowych
// (SplitMix64) - te same wartości przy każdym uruchomieniu
uint64_t splitMix64(uint64_t& state)
{
    state += 0x9e3779b97f4a7c15ull;
    uint64_t z = state;
    z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ull;
    z = (z ^ (z >> 27)) * 0x94d049bb133111ebull;
    return z ^ (z >> 31);
}

// Jednorazowa inicjalizacja jest bezpieczna wielowątkowo dzięki std::call_once,
// więc późniejsze wywołania nie wykonują żadnej pracy.
std::once_flag initFlag;

void initializeTablesInternal()
{
    uint64_t seed = 0x123456789abcdef0ull;

    for (int piece = 0; piece < 13; piece++)
    {
        for (int square = 0; square < 64; square++)
        {
            zobristPiece[piece][square] =
                splitMix64(seed);
        }
    }

    for (int i = 0; i < 2; i++)
    {
        zobristSide[i] = splitMix64(seed);
    }

    for (int i = 0; i < 16; i++)
    {
        zobristCastling[i] = splitMix64(seed);
    }

    for (int i = 0; i < 64; i++)
    {
        zobristEnPassant[i] = splitMix64(seed);
    }
}

void initializeTables()
{
    std::call_once(initFlag, initializeTablesInternal);
}

// Gwarancja, że tablice są zainicjalizowane przed pierwszym użyciem:
// dynamiczna inicjalizacja tej zmiennej następuje przed wejściem do main,
// jeszcze zanim aplikacja uruchomi jakikolwiek wątek wyszukiwania.
namespace
{
struct ZobristAutoInit
{
    ZobristAutoInit()
    {
        initializeTables();
    }
};

const ZobristAutoInit autoInit;
}

bool isEnPassantValid(const Board& board, Square epSquare)
{
    if (epSquare == Square::None)
    {
        return false;
    }

    // The target square must still be empty.  Besides rejecting malformed FEN,
    // this keeps the hash definition identical to the legal EP move definition.
    if (board.pieceAt(epSquare) != Piece::None)
    {
        return false;
    }

    const int epFile = static_cast<int>(epSquare) % 8;
    const int epRank = static_cast<int>(epSquare) / 8;

    const ChessColor side = board.getSideToMove();
    const Piece ownPawn =
        (side == ChessColor::White)
            ? Piece::WhitePawn
            : Piece::BlackPawn;
    const Piece enemyPawn =
        (side == ChessColor::White)
            ? Piece::BlackPawn
            : Piece::WhitePawn;

    // Sprawdź czy pionek przeciwnika stoi na właściwym polu (za polem EP)
    const int capturedRank =
        (side == ChessColor::White)
            ? epRank - 1
            : epRank + 1;

    if (capturedRank < 0 || capturedRank >= 8)
    {
        return false;
    }

    const Square capturedSquare = static_cast<Square>(capturedRank * 8 + epFile);
    if (board.pieceAt(capturedSquare) != enemyPawn)
    {
        return false;
    }

    // Find pawns of the side to move that attack the EP destination.
    // The inverse attack mask is used because the table is indexed by the
    // destination square, not by the pawn's origin square.
    Bitboard attackers = (side == ChessColor::White)
        ? AttackTables::blackPawnAttacks(epSquare)
        : AttackTables::whitePawnAttacks(epSquare);

    Bitboard ownPawns = board.getBitboard(ownPawn);

    return (attackers & ownPawns) != 0;
}

uint64_t calculateHash(const Board& board)
{
    uint64_t hash = 0;

    // Pionki i figury
    for (int square = 0; square < 64; ++square)
    {
        const Piece piece = board.pieceAt(static_cast<Square>(square));

        if (piece != Piece::None)
        {
            hash ^= zobristPiece[
                static_cast<int>(piece)][square];
        }
    }

    // Strona do ruchu
    if (board.getSideToMove() == ChessColor::Black)
    {
        hash ^= zobristSide[1];
    }

    // Prawa roszady
    hash ^= zobristCastling[board.getCastlingRights()];

    // En passant: wpływa na hash TYLKO gdy istnieje realna możliwość
    // wykonania bicia en passant. W przeciwnym razie pozycje różniące się
    // jedynie polem EP otrzymywałyby różne hasze, co psuje Transposition
    // Table (ta sama pozycja z "pustym" a "nieużywalnym" EP traktowana
    // byłaby jako inna).
    const Square ep = board.getEnPassantSquare();
    if (isEnPassantValid(board, ep))
    {
        hash ^= zobristEnPassant[static_cast<int>(ep)];
    }

    return hash;
}
}
