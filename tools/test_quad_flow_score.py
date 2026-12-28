import unittest

import numpy as np

from quad_flow_score import Mesh, catmull_clark, classify_poles, model_total, piece_keeps, regressions

CUBE_CORNERS = [(x, y, z) for x in (-1, 1) for y in (-1, 1) for z in (-1, 1)]
CUBE_SIDES = [(0, 1, 3, 2), (4, 6, 7, 5), (0, 4, 5, 1), (2, 3, 7, 6), (0, 2, 6, 4), (1, 5, 7, 3)]


class QuadFlowScoreTests(unittest.TestCase):
    def test_cube_corners_are_sharp_poles_that_subdivision_rounds(self):
        cube = Mesh(CUBE_CORNERS, CUBE_SIDES)
        poles = classify_poles(cube)
        self.assertEqual((poles["poles"], poles["poles_sharp"], poles["poles_flat"]), (8, 8, 0))
        smooth = catmull_clark(cube)
        self.assertEqual(len(smooth.faces), 24)
        self.assertTrue((smooth.sizes == 4).all())
        self.assertEqual(classify_poles(smooth)["poles"], 8)
        # a cube corner moves to 5/9 of the way out under Catmull-Clark
        self.assertTrue(np.allclose(np.abs(smooth.positions[:8]), 5 / 9))

    def test_only_clear_regressions_of_a_proof_model_fail(self):
        baseline = {"skeleton_bear": {"quad_share_area": 0.95, "distance_mean": 0.17}, "gameboy_sp": {}}
        noise = {"skeleton_bear": {"quad_share_area": 0.94, "distance_mean": 0.18}, "gameboy_sp": {}}
        self.assertEqual(regressions(noise, baseline), [])
        worse = {"skeleton_bear": {"quad_share_area": 0.80, "distance_mean": 0.30}, "gameboy_sp": {}}
        self.assertEqual(len(regressions(worse, baseline)), 2)

    def test_pieces_split_at_plain_unions_and_keep_later_cuts(self):
        group = {
            "kind": "group",
            "children": [
                {"id": 1, "operation": {"type": "union"}},
                {"id": 2, "operation": {"type": "union_smooth"}},
                {"id": 3, "operation": {"type": "union"}},
                {"id": 4, "operation": {"type": "subtract"}},
                {"id": 5, "operation": {"type": "union"}, "visible": False},
            ],
        }
        self.assertEqual(piece_keeps(group), {1: {1, 2, 4}, 3: {3, 4}})

    def test_model_total_adds_counts_and_weighs_shares_by_area(self):
        small, large = Mesh(CUBE_CORNERS, CUBE_SIDES), Mesh(np.array(CUBE_CORNERS) * 2.0, CUBE_SIDES)
        scores = {
            "small": {
                "quads": 6,
                "triangles": 0,
                "poles": 8,
                "inner_vertices": 8,
                "distance_mean": 1.0,
                "distance_max": 1.0,
            },
            "large": {
                "quads": 2,
                "triangles": 4,
                "poles": 0,
                "inner_vertices": 8,
                "distance_mean": 0.0,
                "distance_max": 3.0,
            },
        }
        total = model_total(scores, {"small": small, "large": large})
        self.assertEqual((total["quads"], total["quad_share"], total["pole_share"]), (8, 2 / 3, 0.5))
        self.assertAlmostEqual(total["distance_mean"], 1 / 5)  # the large cube has four times the area
        self.assertEqual(total["distance_max"], 3.0)


if __name__ == "__main__":
    unittest.main()
