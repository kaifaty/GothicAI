#!/usr/bin/env python3
"""Record C++ society-teacher episodes, train a FiLM-SetPointer + minGRU actor, and export .socnet v2 weights."""

from __future__ import annotations

import argparse
import hashlib
import json
import math
from pathlib import Path

import numpy as np

try:
    from . import society_policy_numpy as soc_np
except ImportError:
    import society_policy_numpy as soc_np

try:
    import torch
    import torch.nn as nn
except ImportError:
    torch = None
    nn = None


FORMAT = soc_np.FORMAT
MODEL_VERSION = soc_np.MODEL_VERSION
FEATURE_VERSION = soc_np.FEATURE_VERSION
TEACHER_FORMAT = "gothic-society-teacher"
ARCHITECTURE = soc_np.ARCHITECTURE
MODEL_DIM = soc_np.MODEL_DIM
VALID_RNN_DIMS = soc_np.VALID_RNN_DIMS
DEFAULT_RNN_DIM = 64
DAY_SECONDS = 86_400
ARRAYS = ("npc", "time", "own", "options", "mask", "choice")
SCORE_TIE_TOLERANCE = 1e-5


def layout(metadata):
    return soc_np.layout(metadata)


def record(worlds, config, output, *, seed, episodes, days, world_batch, threads):
    from society_sim import VecSociety

    if not 0 <= seed < 2**64 or episodes < 1 or seed + episodes > 2**64:
        raise ValueError("episode seeds must fit uint64")
    if min(days, world_batch, threads) < 1:
        raise ValueError("days, world batch size, and worker count must be positive")
    output.mkdir(parents=True)
    manifest = dict(format=TEACHER_FORMAT, version=1, episodes=[])
    seen = set()
    for world in worlds:
        for first in range(seed, seed + episodes, world_batch):
            seeds = list(range(first, min(first + world_batch, seed + episodes)))
            sim = VecSociety(str(world), str(config), seeds, threads=threads)
            meta = layout(dict(
                feature_version=sim.feature_version,
                menu_size=sim.stride,
                self_dim=sim.self_dim,
                ctx_dim=sim.ctx_dim,
                persona_dim=sim.persona_dim,
                own_feature_names=sim.own_feature_names,
                option_feature_names=sim.option_feature_names,
            ))
            if manifest.setdefault("layout", meta) != meta:
                raise ValueError("all worlds must share the same feature layout")
            if any((sim.world_hash, value) in seen for value in seeds):
                raise ValueError("duplicate world and seed in dataset")
            chunks = [[] for _ in seeds]
            end = sim.start_time + days * DAY_SECONDS
            while True:
                batch = sim.advance(end)
                if len(batch["npc"]) == 0:
                    break
                times = np.asarray(sim.times, dtype=np.int64)[batch["world"]]
                choice = np.asarray(sim.act_teacher(), dtype=np.int64)
                for index in np.unique(batch["world"]):
                    selected = batch["world"] == index
                    chunks[index].append({key: batch[key][selected] for key in ("npc", "own", "options", "mask")}
                                         | {"time": times[selected], "choice": choice[selected]})
            for value, pieces in zip(seeds, chunks, strict=True):
                if not pieces:
                    raise ValueError(f"no teacher decisions for {world} with seed {value}")
                data = {key: np.concatenate([piece[key] for piece in pieces]) for key in ARRAYS}
                order = np.argsort(data["npc"], kind="stable")
                filename = f"episode-{len(manifest['episodes']):06d}.npz"
                np.savez_compressed(output / filename, **{key: data[key][order] for key in ARRAYS})
                manifest["episodes"].append(dict(world_hash=sim.world_hash, config_hash=sim.config_hash,
                                                 seed=value, rows=len(order)))
                seen.add((sim.world_hash, value))
    (output / "manifest.json").write_text(json.dumps(manifest, indent=2) + "\n", encoding="utf-8")
    return dict(episodes=len(seen), decisions=sum(row["rows"] for row in manifest["episodes"]))


def dataset(paths):
    meta, files, groups = None, [], set()
    for path in paths:
        manifest = json.loads((path / "manifest.json").read_text(encoding="utf-8"))
        if (manifest.get("format"), manifest.get("version")) != (TEACHER_FORMAT, 1):
            raise ValueError(f"unsupported dataset format in {path}")
        current = layout(manifest["layout"])
        if meta is not None and current != meta:
            raise ValueError("datasets use different feature layouts")
        meta = current
        for index, episode in enumerate(manifest["episodes"]):
            key = episode["world_hash"], episode["seed"]
            if key in groups:
                raise ValueError("duplicate world and seed in dataset")
            groups.add(key)
            files.append((path / f"episode-{index:06d}.npz", episode["rows"]))
    if not files:
        raise ValueError("empty society dataset")
    return meta, files, groups


def read_episode(file, rows, meta):
    with np.load(file, allow_pickle=False) as data:
        result = {key: data[key] for key in ARRAYS}
    npc, time, own, options, mask, choice = (result[key] for key in ARRAYS)
    k = meta["menu_size"]
    if (rows < 1 or any(result[key].shape != (rows,) for key in ("npc", "time", "choice"))
            or own.shape != (rows, len(meta["own_feature_names"]))
            or options.shape != (rows, k, len(meta["option_feature_names"])) or mask.shape != (rows, k)
            or own.dtype != np.float32 or options.dtype != np.float32 or mask.dtype != np.uint8
            or any(result[key].dtype.kind not in "iu" for key in ("npc", "time", "choice"))
            or np.any(npc[1:] < npc[:-1]) or np.any((npc[1:] == npc[:-1]) & (time[1:] < time[:-1]))
            or not np.isfinite(own).all() or not np.isfinite(options).all()
            or not np.isin(mask, (0, 1)).all() or np.any(choice < 0) or np.any(choice >= k)
            or not mask[np.arange(rows), choice].all()):
        raise ValueError(f"invalid decision rows in {file}")
    return result


class SocActor(nn.Module if nn is not None else object):
    """FiLM-SetPointer + minGRU decision actor matching C++ SmallNet::SocNet bit-for-bit."""

    def __init__(self, meta: dict, *, model_dim: int = MODEL_DIM, rnn_dim: int = DEFAULT_RNN_DIM):
        if nn is None or torch is None:
            raise ImportError("PyTorch is required to construct SocActor")
        super().__init__()
        meta = layout(meta)
        if model_dim != MODEL_DIM:
            raise ValueError(f"unsupported model_dim: {model_dim} (expected {MODEL_DIM})")
        if rnn_dim not in VALID_RNN_DIMS:
            raise ValueError(f"unsupported rnn_dim: {rnn_dim} (expected one of {VALID_RNN_DIMS})")

        self.self_dim = meta["self_dim"]
        self.ctx_dim = meta["ctx_dim"]
        self.persona_dim = meta["persona_dim"]
        self.option_dim = len(meta["option_feature_names"])
        self.menu_size = meta["menu_size"]
        self.model_dim = model_dim
        self.rnn_dim = rnn_dim
        self.inv_sqrt_d = 1.0 / math.sqrt(float(model_dim))

        f_sc = self.self_dim + self.ctx_dim
        if self.persona_dim > 0:
            self.film = nn.Linear(self.persona_dim, 2 * model_dim)
        else:
            self.film = None
        self.self_in = nn.Linear(f_sc, model_dim)
        self.self_hid = nn.Linear(model_dim, model_dim)
        self.self_ln = nn.LayerNorm(model_dim, eps=1e-5)
        self.mingru_z = nn.Linear(model_dim, rnn_dim)
        self.mingru_h = nn.Linear(model_dim, rnn_dim)
        self.mingru_proj = nn.Linear(rnn_dim, model_dim)
        self.opt_enc = nn.Linear(self.option_dim, model_dim)
        self.pool_q = nn.Linear(model_dim, model_dim)
        self.set_fuse = nn.Linear(2 * model_dim, model_dim)
        self.opt_key = nn.Linear(model_dim, model_dim)

    def _encode_self(self, own):
        f_sc = self.self_dim + self.ctx_dim
        h0 = self.self_in(own[..., :f_sc]).relu()
        h1 = self.self_hid(h0)
        ln = self.self_ln(h1)
        if self.film is not None:
            gamma, beta = self.film(own[..., f_sc:]).split(self.model_dim, dim=-1)
            return (gamma * ln + beta).relu()
        return ln.relu()

    def _set_pointer(self, h_self, options, mask):
        mask_bool = mask.to(dtype=torch.bool)
        # Mask out invalid option inputs before opt_enc so NaN/Inf in padded slots never pollute gradients or logits.
        safe_options = torch.where(mask_bool.unsqueeze(-1), options, options.new_zeros(()))
        e = self.opt_enc(safe_options).relu()
        q_pool = self.pool_q(h_self)
        att = (e * q_pool.unsqueeze(-2)).sum(dim=-1) * self.inv_sqrt_d

        has_valid = mask_bool.any(dim=-1, keepdim=True)
        att_masked = torch.where(
            has_valid,
            att.masked_fill(~mask_bool, float("-inf")),
            att.new_zeros(()),
        )
        alpha = torch.softmax(att_masked, dim=-1)
        alpha = torch.where(mask_bool, alpha, alpha.new_zeros(()))
        c_set = (alpha.unsqueeze(-1) * e).sum(dim=-2)
        c_set = torch.where(has_valid, c_set, c_set.new_zeros(()))

        q_final = self.set_fuse(torch.cat([h_self, c_set], dim=-1)).relu()
        k = self.opt_key(e)
        logits = (k * q_final.unsqueeze(-2)).sum(dim=-1) * self.inv_sqrt_d
        return logits.masked_fill(~mask_bool, float("-inf"))

    def step(self, own, options, mask, hidden=None):
        squeeze = own.ndim == 1
        if squeeze:
            own = own.unsqueeze(0)
            options = options.unsqueeze(0)
            mask = mask.unsqueeze(0)
            if hidden is not None:
                hidden = hidden.unsqueeze(0)

        h_in = self._encode_self(own)
        z = torch.sigmoid(self.mingru_z(h_in))
        h_tilde = self.mingru_h(h_in)
        if hidden is None:
            hidden = own.new_zeros((own.size(0), self.rnn_dim))
        next_hidden = (1.0 - z) * hidden + z * h_tilde
        h_self = self.mingru_proj(next_hidden)
        logits = self._set_pointer(h_self, options, mask)

        if squeeze:
            return logits.squeeze(0), next_hidden.squeeze(0)
        return logits, next_hidden

    def forward(self, own, options, mask, valid=None, hidden=None, *, return_hidden: bool = False):
        if own.ndim <= 2:
            logits, next_hidden = self.step(own, options, mask, hidden=hidden)
            return (logits, next_hidden) if return_hidden else logits

        if own.ndim != 3:
            raise ValueError(f"expected own tensor with 2 or 3 dims, got {own.ndim}")

        batch_size, seq_len, _ = own.shape
        h_in = self._encode_self(own)
        z_all = torch.sigmoid(self.mingru_z(h_in))
        h_tilde_all = self.mingru_h(h_in)
        h = own.new_zeros((batch_size, self.rnn_dim)) if hidden is None else hidden
        valid_bool = valid.to(dtype=torch.bool) if valid is not None else None

        h_steps = []
        for t in range(seq_len):
            z_t = z_all[:, t]
            h_tilde_t = h_tilde_all[:, t]
            h_next = (1.0 - z_t) * h + z_t * h_tilde_t
            if valid_bool is not None:
                h = torch.where(valid_bool[:, t : t + 1], h_next, h)
            else:
                h = h_next
            h_steps.append(h)

        h_seq = torch.stack(h_steps, dim=1)
        h_self = self.mingru_proj(h_seq)

        if options.ndim == 3 and valid_bool is not None:
            logits = self._set_pointer(h_self[valid_bool], options, mask)
        elif options.ndim == 4:
            logits = self._set_pointer(h_self, options, mask)
        else:
            raise ValueError(
                f"incompatible options shape {tuple(options.shape)} for sequence input {tuple(own.shape)}"
            )
        return (logits, h) if return_hidden else logits


def model_for(torch_mod, meta, *, model_dim: int = MODEL_DIM, rnn_dim: int = DEFAULT_RNN_DIM):
    del torch_mod
    return SocActor(meta, model_dim=model_dim, rnn_dim=rnn_dim)


def evaluate_epoch(torch_mod, model, files, meta, *, actors_per_batch, rng=None, optimizer=None):
    model.train(optimizer is not None)
    device = next(model.parameters()).device
    loss_sum = correct = total = 0
    with torch_mod.set_grad_enabled(optimizer is not None):
        for index in (rng.permutation(len(files)) if rng is not None else range(len(files))):
            episode = read_episode(*files[index], meta)
            bounds = np.r_[0, np.flatnonzero(episode["npc"][1:] != episode["npc"][:-1]) + 1, len(episode["npc"])]
            actors = len(bounds) - 1
            order = rng.permutation(actors) if rng is not None else range(actors)
            for first in range(0, actors, actors_per_batch):
                group = [slice(bounds[i], bounds[i + 1]) for i in order[first:first + actors_per_batch]]
                sequences = [torch_mod.as_tensor(episode["own"][rows], dtype=torch_mod.float32) for rows in group]
                own = torch_mod.nn.utils.rnn.pad_sequence(sequences, batch_first=True).to(device)
                valid = (
                    torch_mod.arange(own.size(1))[None, :]
                    < torch_mod.tensor([len(s) for s in sequences])[:, None]
                ).to(device)

                def joined(key, dtype):
                    return torch_mod.as_tensor(
                        np.concatenate([episode[key][rows] for rows in group]),
                        dtype=dtype,
                        device=device,
                    )

                actions = joined("choice", torch_mod.long)
                logits = model(own, joined("options", torch_mod.float32), joined("mask", torch_mod.bool), valid)
                loss = torch_mod.nn.functional.cross_entropy(logits, actions)
                if optimizer is not None:
                    optimizer.zero_grad(set_to_none=True)
                    loss.backward()
                    torch_mod.nn.utils.clip_grad_norm_(model.parameters(), 1.0, error_if_nonfinite=True)
                    optimizer.step()
                loss_sum += float(loss.detach()) * len(actions)
                correct += int((logits.argmax(-1) == actions).sum())
                total += len(actions)
    return dict(decisions=total, cross_entropy=loss_sum / total, agreement=correct / total)


def train(training, validation, output, *, epochs, seed, actors_per_batch, device, rnn_dim=DEFAULT_RNN_DIM):
    import torch as torch_mod

    meta, train_files, train_groups = dataset(training)
    val_meta, val_files, val_groups = dataset(validation)
    if meta != val_meta:
        raise ValueError("training and validation feature layouts differ")
    if train_groups & val_groups:
        raise ValueError("training and validation share world and seed pairs")
    if min(epochs, actors_per_batch) < 1 or not 0 <= seed < 2**64:
        raise ValueError("epochs and actors per batch must be positive and the seed must fit uint64")
    if rnn_dim not in VALID_RNN_DIMS:
        raise ValueError(f"unsupported rnn_dim: {rnn_dim}")
    if str(device).startswith("cuda") and not torch_mod.cuda.is_available():
        raise ValueError("CUDA was requested but is unavailable")
    torch_mod.manual_seed(seed)
    if str(device) == "cpu":
        torch_mod.set_num_threads(1)
    model = model_for(torch_mod, meta, model_dim=MODEL_DIM, rnn_dim=rnn_dim).to(device)
    optimizer = torch_mod.optim.AdamW(model.parameters(), lr=0.001)
    rng = np.random.default_rng(seed)
    best = None
    for epoch in range(1, epochs + 1):
        training_stats = evaluate_epoch(
            torch_mod, model, train_files, meta, actors_per_batch=actors_per_batch, rng=rng, optimizer=optimizer
        )
        validation_stats = evaluate_epoch(torch_mod, model, val_files, meta, actors_per_batch=actors_per_batch)
        stats = dict(epoch=epoch, train=training_stats, validation=validation_stats)
        print(json.dumps(stats, allow_nan=False), flush=True)
        if best is None or validation_stats["cross_entropy"] < best["metrics"]["validation"]["cross_entropy"]:
            best = dict(
                format=FORMAT,
                version=MODEL_VERSION,
                architecture=ARCHITECTURE,
                model_dim=MODEL_DIM,
                rnn_dim=rnn_dim,
                layout=meta,
                metrics=stats,
                seed=seed,
                train_groups=sorted(train_groups),
                validation_groups=sorted(val_groups),
                state_dict={name: value.detach().cpu().clone() for name, value in model.state_dict().items()},
            )
    with output.open("xb") as file:
        torch_mod.save(best, file)
    return best["metrics"]


def load_checkpoint(torch_mod, path):
    checkpoint = torch_mod.load(path, weights_only=True, map_location="cpu")
    if (checkpoint.get("format"), checkpoint.get("version"), checkpoint.get("architecture")) != (
        FORMAT,
        MODEL_VERSION,
        ARCHITECTURE,
    ):
        raise ValueError("unsupported society checkpoint")
    model_dim = checkpoint.get("model_dim", MODEL_DIM)
    rnn_dim = checkpoint.get("rnn_dim", DEFAULT_RNN_DIM)
    meta = layout(checkpoint["layout"])
    model = model_for(torch_mod, meta, model_dim=model_dim, rnn_dim=rnn_dim)
    model.load_state_dict(checkpoint["state_dict"])
    return meta, model.eval()


def export(checkpoint, output):
    import torch as torch_mod

    meta, model = load_checkpoint(torch_mod, checkpoint)
    arrays = {name: np.asarray(value.detach().cpu().numpy(), dtype="<f4") for name, value in model.state_dict().items()}
    ckpt_sha = hashlib.sha256(checkpoint.read_bytes()).hexdigest()
    return soc_np.write_socnet_v2(
        output,
        meta,
        arrays,
        model_dim=model.model_dim,
        rnn_dim=model.rnn_dim,
        checkpoint_sha256=ckpt_sha,
        overwrite=False,
    )


def check(checkpoint, weights, validation):
    import torch as torch_mod

    torch_mod.set_num_threads(1)
    meta, model = load_checkpoint(torch_mod, checkpoint)
    data_meta, files, _ = dataset(validation)
    if data_meta != meta:
        raise ValueError("checkpoint and validation feature layouts differ")

    header, arrays = soc_np.read_socnet_v2(weights)
    if (
        soc_np.layout(header) != meta
        or header.get("model_dim") != model.model_dim
        or header.get("rnn_dim") != model.rnn_dim
        or header.get("checkpoint_sha256") != hashlib.sha256(checkpoint.read_bytes()).hexdigest()
    ):
        raise ValueError("socnet metadata does not match checkpoint")

    expected = {key: value.detach().cpu().numpy() for key, value in model.state_dict().items()}
    if arrays.keys() != expected.keys():
        raise ValueError("socnet tensor keys do not match checkpoint")
    for name, exp_val in expected.items():
        if arrays[name].shape != exp_val.shape or not np.allclose(arrays[name], exp_val, atol=0.0, rtol=0.0):
            raise ValueError(f"socnet tensor {name} values do not match checkpoint")

    max_error = max_hidden_error = 0.0
    decisions = differing = near_ties = 0
    with torch_mod.inference_mode():
        for file, rows in files:
            d = read_episode(file, rows, meta)
            prev_npc = None
            hidden_np = np.zeros(model.rnn_dim, dtype=np.float32)
            torch_hidden = None
            for npc, own, options, mask in zip(d["npc"], d["own"], d["options"], d["mask"], strict=True):
                mask_bool = mask.astype(bool, copy=False)
                if npc != prev_npc:
                    hidden_np = np.zeros(model.rnn_dim, dtype=np.float32)
                    torch_hidden = None
                    prev_npc = npc

                torch_logits_t, torch_hidden = model.step(
                    torch_mod.as_tensor(own, dtype=torch_mod.float32),
                    torch_mod.as_tensor(options, dtype=torch_mod.float32),
                    torch_mod.as_tensor(mask_bool, dtype=torch_mod.bool),
                    torch_hidden,
                )
                torch_scores = torch_logits_t.cpu().numpy()
                exported, scores, hidden_np = soc_np.numpy_forward(arrays, header, own, options, mask_bool, hidden_np)

                max_error = max(max_error, float(np.abs(scores[mask_bool] - torch_scores[mask_bool]).max()))
                max_hidden_error = max(max_hidden_error, float(np.abs(hidden_np - torch_hidden.cpu().numpy()).max()))
                reference = int(np.argmax(np.where(mask_bool, torch_scores, -np.inf)))
                if exported != reference:
                    differing += 1
                    if max(scores[exported] - scores[reference],
                           torch_scores[reference] - torch_scores[exported]) <= SCORE_TIE_TOLERANCE:
                        near_ties += 1
                decisions += 1

    argmax_match = (decisions - differing) / decisions if decisions > 0 else 0.0
    if max_error >= 1e-5 or max_hidden_error >= 1e-5 or differing != near_ties or argmax_match < 0.9999:
        raise ValueError(
            f"socnet parity failed: logits={max_error}, hidden={max_hidden_error}, "
            f"differing choices={differing}, near ties={near_ties}, argmax_match={argmax_match:.6f}"
        )
    return dict(
        decisions=decisions,
        max_logits_error=max_error,
        max_hidden_error=max_hidden_error,
        differing_choices=differing,
        near_tie_choices=near_ties,
        argmax_match=argmax_match,
    )


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    sub = parser.add_subparsers(dest="command", required=True)
    collect = sub.add_parser("record", help="record teacher episodes with one shard per world and seed")
    collect.add_argument("--world", type=Path, action="append", required=True)
    collect.add_argument("--config", type=Path, required=True)
    collect.add_argument("--out", type=Path, required=True)
    collect.add_argument("--seed", type=int, default=0)
    collect.add_argument("--episodes", type=int, default=1)
    collect.add_argument("--days", type=int, default=1)
    collect.add_argument("--world-batch", type=int, default=4)
    collect.add_argument("--threads", type=int, default=1)
    fit = sub.add_parser("train", help="imitate the teacher with validation from unseen episodes")
    fit.add_argument("--train", type=Path, action="append", required=True)
    fit.add_argument("--validation", type=Path, action="append", required=True)
    fit.add_argument("--out", type=Path, required=True)
    fit.add_argument("--epochs", type=int, default=5)
    fit.add_argument("--seed", type=int, default=0)
    fit.add_argument("--actors-per-batch", type=int, default=16)
    fit.add_argument("--rnn-dim", type=int, choices=VALID_RNN_DIMS, default=DEFAULT_RNN_DIM)
    fit.add_argument("--device", choices=("cpu", "cuda"), default="cpu")
    dump = sub.add_parser("export", help="export a checkpoint as a little-endian SmallNet file")
    dump.add_argument("checkpoint", type=Path)
    dump.add_argument("--out", type=Path, required=True)
    verify = sub.add_parser("check", help="compare recurrent PyTorch and exported NumPy decisions on held-out data")
    verify.add_argument("checkpoint", type=Path)
    verify.add_argument("weights", type=Path)
    verify.add_argument("--validation", type=Path, action="append", required=True)
    args = parser.parse_args()
    try:
        if args.command == "record":
            result = record(args.world, args.config, args.out, seed=args.seed, episodes=args.episodes,
                            days=args.days, world_batch=args.world_batch, threads=args.threads)
        elif args.command == "train":
            result = train(args.train, args.validation, args.out, epochs=args.epochs, seed=args.seed,
                           actors_per_batch=args.actors_per_batch, device=args.device, rnn_dim=args.rnn_dim)
        elif args.command == "export":
            result = export(args.checkpoint, args.out)
        else:
            result = check(args.checkpoint, args.weights, args.validation)
    except (ImportError, KeyError, OSError, RuntimeError, ValueError) as exc:
        parser.exit(1, f"society policy: {exc}\n")
    print(json.dumps(result, allow_nan=False))


if __name__ == "__main__":
    main()
