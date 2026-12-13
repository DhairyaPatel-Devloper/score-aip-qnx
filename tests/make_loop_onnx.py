#!/usr/bin/env python3
"""Write tests/data/loop.onnx: an ONNX model whose running time the caller picks.

tests/ort_real.sh uses it to check, against the real ONNX Runtime library,
that the service stops a run that is in progress at the client's deadline.
The model reads the last value of the scan (the speed, x[64]), multiplies it
by 100 million and runs a Loop that many times; each pass adds 1 to the four
scores. Speed 0 finishes at once, so the service's warm-up at load (one run
on zeros) passes; speed 25 asks for 2.5 billion passes, about 48 minutes of
work at the 1.15 us a pass that ONNX Runtime 1.29.1 took on GitHub's runner,
and only a stop inside ONNX Runtime can end it early. ONNX Runtime checks its
terminate flag (RunOptionsSetTerminate) before each node it runs, the nodes
of a Loop body included, so the stop lands within one pass.

Input "scan" float32 [batch, 65], with the batch dimension left open, so the
adapter's rule for a dynamic batch (it runs as 1) is exercised against the
real library too. Output "scores" float32 [1, 4]. Opset 13, IR version 8,
which every ONNX Runtime from 1.14 on reads.

Needs the onnx package (the format library, not ONNX Runtime); the output is
the same bytes on every run.
Usage: tests/make_loop_onnx.py [out]          (default: tests/data/loop.onnx)

SPDX-License-Identifier: Apache-2.0
"""
import os
import sys

import numpy as np
import onnx
from onnx import TensorProto, helper, numpy_helper

PASSES_PER_UNIT = 1e8      # passes per unit of speed: exact in float32


def build():
    tensor = numpy_helper.from_array
    body = helper.make_graph(
        [helper.make_node("Constant", [], ["one"], value=tensor(np.ones((1, 4), np.float32), "one")),
         helper.make_node("Identity", ["cond_in"], ["cond_out"]),
         helper.make_node("Add", ["v_in", "one"], ["v_out"])],
        "one_pass",
        [helper.make_tensor_value_info("i", TensorProto.INT64, []),
         helper.make_tensor_value_info("cond_in", TensorProto.BOOL, []),
         helper.make_tensor_value_info("v_in", TensorProto.FLOAT, [1, 4])],
        [helper.make_tensor_value_info("cond_out", TensorProto.BOOL, []),
         helper.make_tensor_value_info("v_out", TensorProto.FLOAT, [1, 4])])
    inits = [
        tensor(np.array([0, 64], np.int64), "speed_from"),
        tensor(np.array([1, 65], np.int64), "speed_to"),
        tensor(np.full((1, 1), PASSES_PER_UNIT, np.float32), "passes_per_unit"),
        tensor(np.array([], np.int64), "scalar"),
        tensor(np.array(True), "keep_going"),
        tensor(np.zeros((1, 4), np.float32), "zero_scores"),
    ]
    nodes = [
        helper.make_node("Slice", ["scan", "speed_from", "speed_to"], ["speed"]),          # [1, 1]
        helper.make_node("Mul", ["speed", "passes_per_unit"], ["passes_f"]),
        helper.make_node("Cast", ["passes_f"], ["passes_11"], to=TensorProto.INT64),
        helper.make_node("Reshape", ["passes_11", "scalar"], ["passes"]),                  # int64 scalar
        helper.make_node("Loop", ["passes", "keep_going", "zero_scores"], ["scores"], body=body),
    ]
    graph = helper.make_graph(
        nodes, "loop",
        [helper.make_tensor_value_info("scan", TensorProto.FLOAT, ["batch", 65])],
        [helper.make_tensor_value_info("scores", TensorProto.FLOAT, [1, 4])], inits)
    model = helper.make_model(graph, producer_name="score-aip tests/make_loop_onnx.py",
                              opset_imports=[helper.make_opsetid("", 13)])
    model.ir_version = 8
    onnx.checker.check_model(model, full_check=True)
    return model


def main():
    root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    out = sys.argv[1] if len(sys.argv) > 1 else os.path.join(root, "tests", "data", "loop.onnx")
    model = build()
    with open(out, "wb") as f:
        f.write(model.SerializeToString())
    print(f"{out}: {os.path.getsize(out)} bytes")


if __name__ == "__main__":
    main()
