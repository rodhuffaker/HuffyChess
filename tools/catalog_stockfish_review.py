import argparse
import csv
import sys
from collections import defaultdict
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent / "vendor"))
import chess
import chess.pgn


def severity(loss):
    if loss >= 800:
        return "catastrophic"
    if loss >= 500:
        return "blunder"
    if loss >= 300:
        return "major_error"
    if loss >= 100:
        return "mistake"
    return "inaccuracy"


def main():
    parser = argparse.ArgumentParser(description="Classify Stockfish archive-review moves by piece and tactic.")
    parser.add_argument("--pgn", required=True)
    parser.add_argument("--engine-review", required=True)
    parser.add_argument("--output", required=True)
    parser.add_argument("--username", required=True)
    args = parser.parse_args()

    root = Path(args.engine_review)
    out = Path(args.output)
    out.mkdir(parents=True, exist_ok=True)
    game_rows = {row["game_id"]: row for row in csv.DictReader((root / "engine_games.csv").open(encoding="utf-8"))}
    move_rows = defaultdict(list)
    for row in csv.DictReader((root / "engine_moves.csv").open(encoding="utf-8")):
        move_rows[row["game_id"]].append(row)

    fields = [
        "game_id", "date", "color", "result", "opponent", "opening", "move_number", "san", "uci",
        "best_uci", "best_cp", "played_cp", "loss_cp", "eco", "severity", "phase", "moving_piece", "captured_piece", "move_kind",
        "gives_check", "rating", "opponent_rating",
    ]
    catalog = []
    source = open(args.pgn, encoding="utf-8", errors="replace")
    try:
        while True:
            game = chess.pgn.read_game(source)
            if game is None:
                break
            headers = game.headers
            game_id = headers.get("Link", "")
            if game_id not in game_rows:
                continue
            engine_rows = move_rows[game_id]
            row_index = 0
            board = game.board()
            is_white = headers.get("White", "").casefold() == args.username.casefold()
            player_color = chess.WHITE if is_white else chess.BLACK
            for move in game.mainline_moves():
                if board.turn == player_color and row_index < len(engine_rows):
                    row = engine_rows[row_index]
                    moving = board.piece_at(move.from_square)
                    captured = None
                    if board.is_en_passant(move):
                        captured = chess.PAWN
                    elif board.is_capture(move):
                        target = board.piece_at(move.to_square)
                        captured = target.piece_type if target else None
                    loss = float(row["loss_cp"])
                    if board.is_castling(move):
                        move_kind = "castle"
                    elif board.is_capture(move):
                        move_kind = "capture"
                    else:
                        move_kind = "quiet"
                    catalog.append({
                        **row,
                        "result": game_rows[game_id]["result"],
                        "opponent": game_rows[game_id]["opponent"],
                        "severity": severity(loss),
                        "phase": "opening" if int(row["move_number"]) <= 10 else ("middlegame" if int(row["move_number"]) <= 30 else "endgame"),
                        "moving_piece": chess.piece_name(moving.piece_type).title() if moving else "Unknown",
                        "captured_piece": chess.piece_name(captured).title() if captured else "None",
                        "move_kind": move_kind,
                        "gives_check": str(board.gives_check(move)),
                        "rating": game_rows[game_id]["rating"],
                        "opponent_rating": game_rows[game_id]["opponent_rating"],
                    })
                    row_index += 1
                board.push(move)
    finally:
        source.close()

    with (out / "catalog.csv").open("w", newline="", encoding="utf-8") as handle:
        writer = csv.DictWriter(handle, fieldnames=fields)
        writer.writeheader()
        writer.writerows(catalog)

    def table(rows, headers):
        lines = ["| " + " | ".join(headers) + " |", "|" + "|".join("---:" if h not in ("Group", "Move") else "---" for h in headers) + "|"]
        for row in rows:
            lines.append("| " + " | ".join(str(row.get(h, "")) for h in headers) + " |")
        return "\n".join(lines)

    severe = [row for row in catalog if float(row["loss_cp"]) >= 300]
    groups = []
    for label, key in [("Moving piece", "moving_piece"), ("Captured piece", "captured_piece"), ("Phase", "phase"), ("Move kind", "move_kind"), ("Severity", "severity")]:
        grouped = defaultdict(list)
        for row in severe:
            grouped[row[key]].append(row)
        rows = []
        for name, values in grouped.items():
            rows.append({"Group": name, "Moves": len(values), "Games": len({v['game_id'] for v in values}), "Avg loss": round(sum(float(v['loss_cp']) for v in values) / len(values), 1)})
        groups.append((label, rows, ["Group", "Moves", "Games", "Avg loss"]))

    worst = sorted(severe, key=lambda row: float(row["loss_cp"]), reverse=True)[:40]
    worst_rows = [{"Date": row["date"], "Move": f"{row['move_number']}{'...' if row['color'] == 'Black' else '.'} {row['san']}", "Loss": row["loss_cp"], "Piece": row["moving_piece"], "Best": row["best_uci"], "Result": row["result"], "Link": f"[{row['game_id'].split('/')[-1]}]({row['game_id']})"} for row in worst]

    report = [
        f"# Stockfish Blunder Catalog: {args.username}", "",
        f"Analyzed **{len(game_rows)} games** and cataloged **{len(catalog)} player moves**. The classifications use the engine loss from the archived depth-5 review.", "",
        "Severity thresholds: `mistake` >=100cp, `major_error` >=300cp, `blunder` >=500cp, `catastrophic` >=800cp.", "",
    ]
    for label, rows, headers in groups:
        report += [f"## {label}", "", table(sorted(rows, key=lambda r: r["Moves"], reverse=True), headers), ""]
    report += ["## Largest Errors", "", table(worst_rows, ["Date", "Move", "Loss", "Piece", "Best", "Result", "Link"]), ""]
    (out / "report.md").write_text("\n".join(report), encoding="utf-8")
    print(f"cataloged {len(catalog)} moves; severe moves {len(severe)}")


if __name__ == "__main__":
    main()
