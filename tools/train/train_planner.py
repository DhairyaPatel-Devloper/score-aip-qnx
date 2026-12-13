#!/usr/bin/env python3
"""Train the tiny planner (Llama-style, character level) and export it.

The forward pass matches backends/backend_llm.c exactly (RMSNorm, interleaved
RoPE as in llama2.c, SwiGLU, tied embeddings), so the C backend can run the
exported weights and produce the same greedy output.

Usage:
  python3 tools/train/train_planner.py --out models/src/planner-1.0.0 --steps 2500

Writes:
  <out>/planner.aipl   weights in the AIPL v1 format (see docs/FORMATS.md)
  <out>/metrics.json   training and evaluation metrics
  <out>/samples.txt    greedy samples on held-out scenes

SPDX-License-Identifier: Apache-2.0
"""
import argparse
import json
import math
import os
import random
import struct
import sys
import time

import torch
import torch.nn as nn
import torch.nn.functional as F

sys.path.insert(0, os.path.dirname(__file__))
import planner_data as pdata  # noqa: E402


class RMSNorm(nn.Module):
    def __init__(self, dim, eps=1e-5):
        super().__init__()
        self.eps = eps
        self.weight = nn.Parameter(torch.ones(dim))

    def forward(self, x):
        return x * torch.rsqrt(x.pow(2).mean(-1, keepdim=True) + self.eps) * self.weight


def rope_tables(head_dim, seq_len):
    # llama2.c: freq = 1 / 10000^(j/head_dim) for even j in [0, head_dim)
    j = torch.arange(0, head_dim, 2, dtype=torch.float32)
    freq = 1.0 / (10000.0 ** (j / head_dim))
    pos = torch.arange(seq_len, dtype=torch.float32)
    ang = torch.outer(pos, freq)  # (T, head_dim/2)
    return torch.cos(ang), torch.sin(ang)


def apply_rope(x, cos, sin):
    # x: (B, H, T, D); rotate interleaved pairs (0,1), (2,3), ...
    x0 = x[..., 0::2]
    x1 = x[..., 1::2]
    c = cos[None, None, : x.shape[2], :]
    s = sin[None, None, : x.shape[2], :]
    r0 = x0 * c - x1 * s
    r1 = x0 * s + x1 * c
    return torch.stack((r0, r1), dim=-1).flatten(-2)


class Block(nn.Module):
    def __init__(self, dim, n_heads, hidden):
        super().__init__()
        self.n_heads = n_heads
        self.head_dim = dim // n_heads
        self.att_norm = RMSNorm(dim)
        self.wq = nn.Linear(dim, dim, bias=False)
        self.wk = nn.Linear(dim, dim, bias=False)
        self.wv = nn.Linear(dim, dim, bias=False)
        self.wo = nn.Linear(dim, dim, bias=False)
        self.ffn_norm = RMSNorm(dim)
        self.w1 = nn.Linear(dim, hidden, bias=False)
        self.w2 = nn.Linear(hidden, dim, bias=False)
        self.w3 = nn.Linear(dim, hidden, bias=False)

    def forward(self, x, cos, sin):
        B, T, C = x.shape
        h = self.att_norm(x)
        q = self.wq(h).view(B, T, self.n_heads, self.head_dim).transpose(1, 2)
        k = self.wk(h).view(B, T, self.n_heads, self.head_dim).transpose(1, 2)
        v = self.wv(h).view(B, T, self.n_heads, self.head_dim).transpose(1, 2)
        q = apply_rope(q, cos, sin)
        k = apply_rope(k, cos, sin)
        y = F.scaled_dot_product_attention(q, k, v, is_causal=True)
        y = y.transpose(1, 2).contiguous().view(B, T, C)
        x = x + self.wo(y)
        h = self.ffn_norm(x)
        x = x + self.w2(F.silu(self.w1(h)) * self.w3(h))
        return x


class TinyLlama(nn.Module):
    def __init__(self, vocab, dim, n_layers, n_heads, hidden, seq_len):
        super().__init__()
        self.cfg = dict(vocab=vocab, dim=dim, n_layers=n_layers, n_heads=n_heads,
                        hidden=hidden, seq_len=seq_len)
        self.tok = nn.Embedding(vocab, dim)
        self.blocks = nn.ModuleList([Block(dim, n_heads, hidden) for _ in range(n_layers)])
        self.norm = RMSNorm(dim)
        cos, sin = rope_tables(dim // n_heads, seq_len)
        self.register_buffer("cos", cos, persistent=False)
        self.register_buffer("sin", sin, persistent=False)
        for name, p in self.named_parameters():
            if p.dim() == 2:
                nn.init.normal_(p, mean=0.0, std=0.02)
            if name.endswith("wo.weight") or name.endswith("w2.weight"):
                nn.init.normal_(p, mean=0.0, std=0.02 / math.sqrt(2 * n_layers))

    def forward(self, idx):
        x = self.tok(idx)
        for b in self.blocks:
            x = b(x, self.cos, self.sin)
        x = self.norm(x)
        return x @ self.tok.weight.t()  # tied classifier


def encode(text, stoi):
    return [stoi[c] for c in text]


def build_tensors(examples, stoi, seq_len, pad_id):
    xs, ys, ms = [], [], []
    for scene, plan, _ in examples:
        ids = encode(scene + plan, stoi)
        assert len(ids) <= seq_len + 1, (scene, plan)
        start = len(scene)  # predict tokens from the first plan char onward
        x = ids[:-1]
        y = ids[1:]
        m = [0] * len(y)
        for t in range(start - 1, len(y)):
            m[t] = 1
        pad = seq_len - len(x)
        xs.append(x + [pad_id] * pad)
        ys.append(y + [pad_id] * pad)
        ms.append(m + [0] * pad)
    return (torch.tensor(xs, dtype=torch.long), torch.tensor(ys, dtype=torch.long),
            torch.tensor(ms, dtype=torch.float32))


@torch.no_grad()
def greedy(model, prompt_ids, max_new, stop_id):
    ids = list(prompt_ids)
    out = []
    for _ in range(max_new):
        if len(ids) >= model.cfg["seq_len"]:
            break
        logits = model(torch.tensor([ids]))[0, -1]
        nxt = int(torch.argmax(logits))
        out.append(nxt)
        ids.append(nxt)
        if nxt == stop_id:
            break
    return out


def export_aipl(model, vocab_chars, path):
    c = model.cfg
    with open(path, "wb") as f:
        f.write(b"AIPL")
        f.write(struct.pack("<I", 1))
        f.write(struct.pack("<6i", c["dim"], c["hidden"], c["n_layers"], c["n_heads"],
                            c["vocab"], c["seq_len"]))
        vb = vocab_chars.encode("ascii")
        assert len(vb) == c["vocab"]
        f.write(vb)
        f.write(b"\0" * ((4 - len(vb) % 4) % 4))

        def w(t):
            f.write(t.detach().to(torch.float32).contiguous().numpy().tobytes())

        w(model.tok.weight)
        for b in model.blocks:
            w(b.att_norm.weight)
        for name in ("wq", "wk", "wv", "wo"):
            for b in model.blocks:
                w(getattr(b, name).weight)
        for b in model.blocks:
            w(b.ffn_norm.weight)
        for name in ("w1", "w2", "w3"):
            for b in model.blocks:
                w(getattr(b, name).weight)
        w(model.norm.weight)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--out", required=True)
    ap.add_argument("--steps", type=int, default=2500)
    ap.add_argument("--batch", type=int, default=64)
    ap.add_argument("--dim", type=int, default=64)
    ap.add_argument("--layers", type=int, default=4)
    ap.add_argument("--heads", type=int, default=4)
    ap.add_argument("--hidden", type=int, default=176)
    ap.add_argument("--seq", type=int, default=128)
    ap.add_argument("--lr", type=float, default=3e-3)
    ap.add_argument("--train-n", type=int, default=120000)
    ap.add_argument("--eval-n", type=int, default=1000)
    ap.add_argument("--seed", type=int, default=2026)
    ap.add_argument("--threads", type=int, default=2)
    args = ap.parse_args()

    torch.manual_seed(args.seed)
    random.seed(args.seed)
    torch.set_num_threads(args.threads)
    os.makedirs(args.out, exist_ok=True)

    vocab_chars = pdata.vocabulary()
    stoi = {ch: i for i, ch in enumerate(vocab_chars)}
    pad_id = stoi["\n"]
    train = pdata.corpus(args.train_n, seed=args.seed)
    held = pdata.corpus(args.eval_n, seed=args.seed + 7777)
    X, Y, M = build_tensors(train, stoi, args.seq, pad_id)

    model = TinyLlama(len(vocab_chars), args.dim, args.layers, args.heads, args.hidden, args.seq)
    n_params = sum(p.numel() for p in model.parameters())
    print(f"params={n_params} vocab={len(vocab_chars)} train={len(train)}", flush=True)
    opt = torch.optim.AdamW(model.parameters(), lr=args.lr, betas=(0.9, 0.95), weight_decay=0.01)

    warm = 100
    t0 = time.time()
    log = []
    for step in range(1, args.steps + 1):
        lr = args.lr * min(1.0, step / warm) * 0.5 * (1 + math.cos(math.pi * min(1.0, step / args.steps)))
        lr = max(lr, args.lr * 0.02)
        for g in opt.param_groups:
            g["lr"] = lr
        idx = torch.randint(0, X.shape[0], (args.batch,))
        x, y, m = X[idx], Y[idx], M[idx]
        logits = model(x)
        loss_all = F.cross_entropy(logits.view(-1, logits.shape[-1]), y.view(-1), reduction="none")
        loss = (loss_all * m.view(-1)).sum() / m.sum()
        opt.zero_grad(set_to_none=True)
        loss.backward()
        torch.nn.utils.clip_grad_norm_(model.parameters(), 1.0)
        opt.step()
        if step % 50 == 0 or step == 1:
            el = time.time() - t0
            print(f"step {step}/{args.steps} loss {loss.item():.4f} lr {lr:.5f} {el:.0f}s", flush=True)
            log.append({"step": step, "loss": round(loss.item(), 5), "seconds": round(el, 1)})

    model.eval()
    stop_id = stoi["\n"]
    exact = action_ok = 0
    samples = []
    for i, (scene, plan, action) in enumerate(held):
        out = greedy(model, encode(scene, stoi), 96, stop_id)
        text = "".join(vocab_chars[t] for t in out)
        exact += int(text == plan)
        got_action = text[5:].split(",")[0] if text.startswith("PLAN ") else ""
        action_ok += int(got_action == action)
        if i < 40:
            samples.append(f"{scene}  want: {plan}  got:  {text}")
    metrics = {
        "params": n_params,
        "config": model.cfg,
        "train_examples": len(train),
        "eval_examples": len(held),
        "steps": args.steps,
        "final_loss": log[-1]["loss"],
        "eval_action_accuracy": round(action_ok / len(held), 4),
        "eval_exact_match": round(exact / len(held), 4),
        "train_seconds": round(time.time() - t0, 1),
        "seed": args.seed,
        "log": log,
    }
    export_aipl(model, vocab_chars, os.path.join(args.out, "planner.aipl"))
    torch.save(model.state_dict(), os.path.join(args.out, "planner.pt"))
    with open(os.path.join(args.out, "metrics.json"), "w") as f:
        json.dump(metrics, f, indent=2)
    with open(os.path.join(args.out, "samples.txt"), "w") as f:
        f.write("\n".join(samples))
    print(json.dumps({k: v for k, v in metrics.items() if k != "log"}, indent=2))


if __name__ == "__main__":
    main()
