import unittest

from deck_rims import rim
from mesh_quality import measure, read_obj


class MeshQualityTests(unittest.TestCase):
    def setUp(self):
        self.vertices = [(0, 0, 0), (1, 0, 0), (1, 1, 0), (0, 1, 0),
                         (4, 0, 0), (4, 1, 0)]
        self.faces = [(0, 1, 2, 3), (1, 4, 5, 2)]

    def test_spacing_and_region_boundary(self):
        report = measure(self.vertices, self.faces)
        self.assertEqual(report["adjacent_area_ratio_p95"], 3)
        self.assertEqual(report["quad_angle_error_p95_deg"], 0)
        self.assertEqual(report["run_pairs"], 2)
        self.assertEqual(report["run_length_ratio_p95"], 3)
        region = measure(self.vertices, self.faces, bounds=[0, 0, -1, 1, 1, 1])
        self.assertEqual(region["valence"], {2: 2, 3: 2})
        self.assertIsNone(region["adjacent_area_ratio_p95"])

    def test_continuation_counts_both_directions_and_turns(self):
        report = measure(self.vertices, self.faces)
        self.assertEqual(report["continuation_median_deg"], 90)
        self.assertAlmostEqual(report["straight_fraction"], 4/14)
        # Exclude the second face by centroid, but keep the continuation
        # through both shared vertices at the region boundary.
        region = measure(self.vertices, self.faces, bounds=[0, 0, -1, 1, 1, 1])
        self.assertAlmostEqual(region["straight_fraction"], 4/10)

    def test_mixed_edges_use_polygon_areas(self):
        report = measure(self.vertices, [self.faces[0], (1, 4, 2)])
        self.assertEqual(report["mixed_edges"], 1)
        self.assertEqual(report["mixed_area_ratio_p95"], 1.5)
        self.assertIsNone(measure(self.vertices, self.faces)["mixed_area_ratio_p95"])

    def test_crease_is_excluded(self):
        self.vertices[4:] = [(1, 0, 3), (1, 1, 3)]
        self.assertIsNone(measure(self.vertices, self.faces)["adjacent_area_ratio_p95"])

    def test_rim_requires_a_complete_cycle_around_the_opening(self):
        points = [(-1, -1, 0), (1, -1, 0), (1, 1, 0), (-1, 1, 0)]
        edges = [(0, 1, 2), (1, 2, 1), (2, 3, 0), (3, 0, 2)]

        def check(path):
            return rim(points, path, 0, 0, 1, 1, 0, -0.5, 0.1)

        self.assertEqual(check(edges), (8, 0.5, 0.75))
        self.assertIsNone(check(edges[:-1]))
        # A chord across the middle cannot substitute for a missing side.
        self.assertIsNone(check(edges[:2] + [(0, 2, 2)]))
        # A small cycle crossing the reference ray twice does not enclose the hole.
        points[:] = [(0.96, -0.2, 0), (1.04, -0.2, 0),
                     (1.04, 0.2, 0), (0.96, 0.2, 0)]
        self.assertIsNone(check(edges))

    def test_filter_and_relative_indices(self):
        obj = "v 0 0 0\nv 12 0 0\nv 0 1 0\no skip\nf 1 2 3\no shell\nf -3//1 -2//1 -1//1"
        result = measure(*read_obj(obj.splitlines(), "shell"))
        self.assertEqual(result["runtime_triangles"], 1)
        self.assertEqual(result["thin_triangles"], 1)


if __name__ == "__main__":
    unittest.main()
