import unittest

import numpy as np

from quad_flow_score import Mesh, catmull_clark, classify_poles, regressions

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


if __name__ == "__main__":
    unittest.main()
