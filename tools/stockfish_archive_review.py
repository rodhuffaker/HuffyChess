import argparse
import csv
import os
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent / "vendor"))
import chess.pgn
import chess.engine


def cp_score(score, color):
    # Cap mate scores so one forced mate does not swamp aggregate centipawn stats.
    return score.pov(color).score(mate_score=1000)


def main():
    parser = argparse.ArgumentParser(description="Review a Chess.com PGN archive with Stockfish.")
    parser.add_argument("--pgn", required=True)
    parser.add_argument("--engine", required=True)
    parser.add_argument("--output", required=True)
    parser.add_argument("--username", required=True)
    parser.add_argument("--depth", type=int, default=7)
    parser.add_argument("--max-games", type=int, default=0)
    parser.add_argument("--max-player-ply", type=int, default=0)
    args = parser.parse_args()

    out = Path(args.output)
    out.mkdir(parents=True, exist_ok=True)
    games_path = out / "engine_games.csv"
    moves_path = out / "engine_moves.csv"
    done_path = out / "engine_done.txt"

    done = set()
    if done_path.exists():
        done = set(done_path.read_text(encoding="utf-8").splitlines())

    games_file = games_path.open("a", newline="", encoding="utf-8")
    moves_file = moves_path.open("a", newline="", encoding="utf-8")
    games_writer = csv.DictWriter(games_file, fieldnames=[
        "game_id", "date", "time_class", "color", "result", "opponent", "rating",
        "opponent_rating", "eco", "opening", "player_moves", "avg_loss_cp",
        "losses_50", "mistakes_100", "blunders_200", "worst_loss_cp", "worst_move",
    ])
    moves_writer = csv.DictWriter(moves_file, fieldnames=[
        "game_id", "date", "color", "move_number", "san", "uci", "best_uci",
        "best_cp", "played_cp", "loss_cp", "eco", "opening", "opponent",
    ])
    if games_file.tell() == 0:
        games_writer.writeheader()
    if moves_file.tell() == 0:
        moves_writer.writeheader()

    engine = chess.engine.SimpleEngine.popen_uci(args.engine)
    try:
        engine.configure({"Threads": 2, "Hash": 256})
        source = open(args.pgn, encoding="utf-8", errors="replace")
        processed = 0
        try:
            while True:
                game = chess.pgn.read_game(source)
                if game is None:
                    break
                headers = game.headers
                game_id = headers.get("Link", headers.get("Site", ""))
                if not game_id or game_id in done:
                    continue
                if args.max_games and processed >= args.max_games:
                    break
                white = headers.get("White", "")
                black = headers.get("Black", "")
                is_white = white.casefold() == args.username.casefold()
                if not is_white and black.casefold() != args.username.casefold():
                    continue
                color = "White" if is_white else "Black"
                opponent = black if is_white else white
                board = game.board()
                rows = []
                player_ply = 0
                for move in game.mainline_moves():
                    if board.turn == (chess.WHITE if is_white else chess.BLACK):
                        player_ply += 1
                        if args.max_player_ply and player_ply > args.max_player_ply:
                            break
                        best_info = engine.analyse(board, chess.engine.Limit(depth=args.depth))
                        played_info = engine.analyse(board, chess.engine.Limit(depth=args.depth), root_moves=[move])
                        player_color = chess.WHITE if is_white else chess.BLACK
                        best_score = cp_score(best_info["score"], player_color)
                        played_score = cp_score(played_info["score"], player_color)
                        loss = max(0, best_score - played_score)
                        best_move = best_info.get("pv", [move])[0]
                        rows.append({
                            "game_id": game_id,
                            "date": headers.get("UTCDate", headers.get("Date", "")),
                            "color": color,
                            "move_number": board.fullmove_number,
                            "san": board.san(move),
                            "uci": move.uci(),
                            "best_uci": best_move.uci(),
                            "best_cp": best_score,
                            "played_cp": played_score,
                            "loss_cp": loss,
                            "eco": headers.get("ECO", ""),
                            "opening": headers.get("ECOUrl", "").split("/")[-1].replace("-", " "),
                            "opponent": opponent,
                        })
                    board.push(move)
                if not rows:
                    continue
                for row in rows:
                    moves_writer.writerow(row)
                loss_values = [int(row["loss_cp"]) for row in rows]
                worst = max(rows, key=lambda row: int(row["loss_cp"]))
                result = headers.get("Result", "")
                player_result = "Win" if (is_white and result == "1-0") or (not is_white and result == "0-1") else ("Draw" if result == "1/2-1/2" else "Loss")
                games_writer.writerow({
                    "game_id": game_id,
                    "date": headers.get("UTCDate", headers.get("Date", "")),
                    "time_class": headers.get("TimeClass", ""),
                    "color": color,
                    "result": player_result,
                    "opponent": opponent,
                    "rating": headers.get("WhiteElo" if is_white else "BlackElo", ""),
                    "opponent_rating": headers.get("BlackElo" if is_white else "WhiteElo", ""),
                    "eco": headers.get("ECO", ""),
                    "opening": headers.get("ECOUrl", "").split("/")[-1].replace("-", " "),
                    "player_moves": len(rows),
                    "avg_loss_cp": round(sum(loss_values) / len(loss_values), 1),
                    "losses_50": sum(value >= 50 for value in loss_values),
                    "mistakes_100": sum(value >= 100 for value in loss_values),
                    "blunders_200": sum(value >= 200 for value in loss_values),
                    "worst_loss_cp": worst["loss_cp"],
                    "worst_move": f"{worst['move_number']}{'.' if color == 'White' else '...'} {worst['san']} (best {worst['best_uci']})",
                })
                games_file.flush()
                moves_file.flush()
                with done_path.open("a", encoding="utf-8") as done_file:
                    done_file.write(game_id + "\n")
                processed += 1
                if processed % 10 == 0:
                    print(f"processed {processed} games", flush=True)
        finally:
            source.close()
    finally:
        engine.quit()
        games_file.close()
        moves_file.close()


if __name__ == "__main__":
    main()
