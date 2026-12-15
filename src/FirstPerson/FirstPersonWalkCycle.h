#pragma once
#include <array>
#include <limits>

namespace OpenXcom
{

/// Fit an eight-frame loop, including the last step back to the first.
/// Keep only the best few candidates per phase. No allocation or per-frame
/// work in the renderer. The caller supplies the cost of changing pose.
template<typename Pose, int Limit = 6>
class WalkCycle
{
	struct Candidate { Pose pose{}; double score = 0; };
	struct Phase { Candidate choices[Limit]; int count = 0; };
	Phase _phase[8];

public:
	void offer(int phase, const Pose &pose, double score)
	{
		auto &p = _phase[phase];
		int i = p.count;
		while (i && p.choices[i - 1].score < score)
		{
			if (i < Limit) p.choices[i] = p.choices[i - 1];
			--i;
		}
		if (i < Limit) p.choices[i] = { pose, score };
		if (p.count < Limit) ++p.count;
	}

	template<typename Cost>
	std::array<Pose, 8> solve(Cost cost) const
	{
		const double none = std::numeric_limits<double>::lowest();
		double best = none;
		std::array<Pose, 8> path{};
		for (const auto &p : _phase) if (!p.count) return path;
		for (int start = 0; start < _phase[0].count; ++start)
		{
			int parent[8][Limit] = {};
			double scores[8][Limit];
			for (int t = 0; t < 8; ++t) for (double &s : scores[t]) s = none;
			scores[0][start] = _phase[0].choices[start].score;
			for (int t = 1; t < 8; ++t)
			{
				for (int i = 0; i < _phase[t].count; ++i)
				{
					const Candidate &now = _phase[t].choices[i];
					for (int j = 0; j < _phase[t - 1].count; ++j)
					{
						if (scores[t - 1][j] == none) continue;
						const double s = scores[t - 1][j] + now.score - cost(_phase[t - 1].choices[j].pose, now.pose);
						if (s <= scores[t][i]) continue;
						scores[t][i] = s;
						parent[t][i] = j;
					}
				}
			}
			for (int i = 0; i < _phase[7].count; ++i)
			{
				const double s = scores[7][i] - cost(_phase[7].choices[i].pose, _phase[0].choices[start].pose);
				if (s <= best) continue;
				best = s;
				int k = i;
				for (int t = 7; t >= 0; --t)
				{
					path[t] = _phase[t].choices[k].pose;
					k = parent[t][k];
				}
			}
		}
		return path;
	}
};

}
