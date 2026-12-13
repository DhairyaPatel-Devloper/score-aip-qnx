#!/usr/bin/env python3
"""Synthetic driving scenes and rule-based plans for the tiny planner model.

The planner is a stand-in for a real LLM copilot. It is trained on text
generated here, so its "knowledge" is exactly these rules. The point of the
model in this project is real token-by-token compute with a deadline, not
driving skill.

Scene line:  "SCENE <object> <distance>m <lane> <speed>kmh <road>"
Plan line:   "PLAN <action>[, <extra>]."

SPDX-License-Identifier: Apache-2.0
"""
import random

OBJECTS = ["pedestrian", "cyclist", "car", "truck", "debris", "animal"]
VULNERABLE = {"pedestrian", "cyclist", "animal"}
LANES = ["ego", "left", "right"]
ROADS = ["dry", "wet", "icy"]
DECEL = {"dry": 7.0, "wet": 5.0, "icy": 2.5}  # m/s^2, assumed braking capability
REACTION_S = 1.0


def stopping_distance(speed_kmh: int, road: str) -> float:
    v = speed_kmh / 3.6
    return v * REACTION_S + v * v / (2.0 * DECEL[road])


def plan_for(obj: str, dist: int, lane: str, speed: int, road: str) -> str:
    """Rule-based target plan. Returns the action code and the plan text."""
    if lane == "ego":
        d_stop = stopping_distance(speed, road)
        if dist < d_stop:
            action = "EMERGENCY BRAKE"
            extra = "sound horn" if obj in VULNERABLE else "hazard lights"
        elif dist < 2.0 * d_stop:
            action = "brake firmly"
            extra = f"hold distance to {obj}"
        else:
            action = "ease off"
            extra = f"monitor {obj} ahead"
    else:
        if obj in VULNERABLE and dist < 30:
            action = "slow down"
            extra = f"give {obj} room on {lane}"
        else:
            action = "keep lane"
            extra = f"monitor {lane} lane"
    if road == "wet":
        extra += ", extra gap on wet road"
    elif road == "icy":
        extra += ", no sharp steering on ice"
    return action, f"PLAN {action}, {extra}.\n"


def make_example(rng: random.Random):
    obj = rng.choice(OBJECTS)
    lane = rng.choices(LANES, weights=[0.55, 0.225, 0.225])[0]
    speed = rng.randrange(20, 121, 2)
    road = rng.choices(ROADS, weights=[0.5, 0.3, 0.2])[0]
    # Bias distances toward the decision boundaries so the model sees them.
    d_stop = stopping_distance(speed, road)
    if lane == "ego" and rng.random() < 0.6:
        dist = int(round(rng.uniform(0.5 * d_stop, 2.6 * d_stop)))
    else:
        dist = rng.randrange(4, 121)
    dist = max(3, min(150, dist))
    scene = f"SCENE {obj} {dist}m {lane} {speed}kmh {road}\n"
    action, plan = plan_for(obj, dist, lane, speed, road)
    return scene, plan, action


def vocabulary():
    chars = set("\n ,.:-")
    chars.update("abcdefghijklmnopqrstuvwxyz")
    chars.update("ABCDEFGHIJKLMNOPQRSTUVWXYZ")
    chars.update("0123456789")
    return "".join(sorted(chars))


def corpus(n: int, seed: int):
    rng = random.Random(seed)
    return [make_example(rng) for _ in range(n)]


if __name__ == "__main__":
    for scene, plan, action in corpus(8, 1):
        print(scene + plan, end="")
