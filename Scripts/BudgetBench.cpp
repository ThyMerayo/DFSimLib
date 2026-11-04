// Throwaway synthetic benchmark for the budgets in docs/requirements.md ("Budgets"). It is not part of the plugin and does not use Unreal: it times the
// kinds of work the planned simulation does on 1,000,000 structures, single threaded, so the numbers can be scaled to a target by a measured ratio.
//
//   clang++ -O2 -std=c++17 Scripts/BudgetBench.cpp -o BudgetBench.exe
//   BudgetBench.exe [--entities N] [--noise THREADS] [--runs N]
//
// --noise starts that many threads that stream through memory, to stand in for a busy machine with shared memory bandwidth (a console's cores and GPU).
// Every scenario runs --runs times (default 5) and reports the median.

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace
{
	using Clock = std::chrono::steady_clock;

	double MsSince(Clock::time_point Start)
	{
		return std::chrono::duration<double, std::milli>(Clock::now() - Start).count();
	}

	struct Pcg
	{
		uint64_t State = 0x853c49e6748fea9bULL;
		uint32_t Next()
		{
			const uint64_t Old = State;
			State = Old * 6364136223846793005ULL + 1442695040888963407ULL;
			const uint32_t Xor = static_cast<uint32_t>(((Old >> 18u) ^ Old) >> 27u);
			const uint32_t Rot = static_cast<uint32_t>(Old >> 59u);
			return (Xor >> Rot) | (Xor << ((~Rot + 1u) & 31u));
		}
		uint32_t Bounded(uint32_t Bound) { return static_cast<uint32_t>((static_cast<uint64_t>(Next()) * Bound) >> 32); }
	};

	uint64_t Mix(uint64_t X)
	{
		X ^= X >> 30;
		X *= 0xbf58476d1ce4e5b9ULL;
		X ^= X >> 27;
		X *= 0x94d049bb133111ebULL;
		X ^= X >> 31;
		return X;
	}

	// One structure as the planned state holds it: where it is (cells and levels), its kind, rotation, owner, support, and a few state words for the behavior
	struct Entity
	{
		int32_t X, Y, Z;
		uint16_t Kind;
		uint8_t Rotation;
		uint8_t Owner;
		uint32_t Support;
		uint32_t Next; // the structure it passes items to (belts), or none
		uint32_t Generation;
		uint32_t Item;	// item on it, or none
		uint32_t Count; // quantity
		uint32_t Progress;
		uint32_t Spare;
	};
	static_assert(sizeof(Entity) == 44, "keep the record size in step with the report");

	uint64_t HashEntity(uint32_t Id, const Entity& E)
	{
		uint64_t H = Mix(Id);
		H = Mix(H ^ (static_cast<uint64_t>(static_cast<uint32_t>(E.X)) << 32 | static_cast<uint32_t>(E.Y)));
		H = Mix(H ^ (static_cast<uint64_t>(static_cast<uint32_t>(E.Z)) << 32 | E.Kind << 16 | E.Rotation << 8 | E.Owner));
		H = Mix(H ^ (static_cast<uint64_t>(E.Support) << 32 | E.Next));
		H = Mix(H ^ (static_cast<uint64_t>(E.Generation) << 32 | E.Item));
		H = Mix(H ^ (static_cast<uint64_t>(E.Count) << 32 | E.Progress));
		return H;
	}

	struct World
	{
		std::vector<Entity> Entities;
		std::vector<uint32_t> Chain; // for the belt scenario: the order in which belts pass items on
	};

	// Builds N structures: runs of belts (consecutive in space) with the rest being machines and walls. Ids are either laid out in building order
	// (each run's ids consecutive) or shuffled, which is what a world built over hours and with removals looks like.
	World MakeWorld(uint32_t N, bool bShuffled)
	{
		World W;
		W.Entities.resize(N);
		Pcg Rng;
		std::vector<uint32_t> Slot(N);
		for (uint32_t I = 0; I < N; ++I)
		{
			Slot[I] = I;
		}
		if (bShuffled)
		{
			for (uint32_t I = N - 1; I > 0; --I)
			{
				std::swap(Slot[I], Slot[Rng.Bounded(I + 1)]);
			}
		}
		// Runs of 64 belts along X in a 4 km world, 1 m apart
		for (uint32_t I = 0; I < N; ++I)
		{
			Entity& E = W.Entities[Slot[I]];
			const uint32_t Run = I / 64, Pos = I % 64;
			E.X = static_cast<int32_t>(((Run * 2654435761u) % 3900u) * 10 + Pos * 10);
			E.Y = static_cast<int32_t>(((Run * 40503u) % 40000u));
			E.Z = 0;
			E.Kind = static_cast<uint16_t>(Run % 100);
			E.Rotation = 0;
			E.Owner = static_cast<uint8_t>(Run % 8);
			E.Support = Pos == 0 ? 0xffffffffu : Slot[I - 1];
			E.Next = Pos == 63 || I + 1 >= N ? 0xffffffffu : Slot[I + 1];
			E.Generation = 1;
			E.Item = Rng.Bounded(2);
			E.Count = Rng.Bounded(100);
			E.Progress = 0;
			E.Spare = 0;
		}
		return W;
	}

	// One belt step for an active structure: if it holds an item and the next one is free, pass it on
	void StepBelt(World& W, uint32_t Id, uint32_t Tick)
	{
		Entity& E = W.Entities[Id];
		if (E.Next == 0xffffffffu)
		{
			return;
		}
		Entity& N = W.Entities[E.Next];
		if (E.Item != 0 && N.Item == 0)
		{
			N.Item = E.Item;
			E.Item = 0;
		}
		else if (E.Item == 0 && N.Item == 0 && ((Tick + Id) & 7) == 0)
		{
			E.Item = 1; // a source feeding the line
		}
		E.Progress += 1;
	}

	std::atomic<bool> bStopNoise{ false };

	void Noise()
	{
		std::vector<uint64_t> Buffer(32 * 1024 * 1024 / 8, 1); // 32 MiB per thread, past any core's cache
		uint64_t Sum = 0;
		while (!bStopNoise.load(std::memory_order_relaxed))
		{
			for (size_t I = 0; I < Buffer.size(); I += 8)
			{
				Buffer[I] += Sum;
				Sum += Buffer[I];
			}
		}
		if (Sum == 42)
		{
			std::puts("");
		}
	}

	double Median(std::vector<double> V)
	{
		std::sort(V.begin(), V.end());
		return V[V.size() / 2];
	}

	template <typename F> double Time(int Runs, F&& Body)
	{
		std::vector<double> Times;
		for (int Run = 0; Run < Runs; ++Run)
		{
			const auto Start = Clock::now();
			Body();
			Times.push_back(MsSince(Start));
		}
		return Median(Times);
	}

	volatile uint64_t Sink;

	// The hash of one structure with a wide multiply (a 64 x 64 -> 128 bit product folded to 64 bits): 4 multiplies for the whole record, against the 18 of HashEntity
	uint64_t Mum(uint64_t A, uint64_t B)
	{
		const unsigned __int128 R = static_cast<unsigned __int128>(A) * B;
		return static_cast<uint64_t>(R) ^ static_cast<uint64_t>(R >> 64);
	}

	uint64_t HashEntityFast(uint32_t Id, const Entity& E)
	{
		const uint64_t W0 = static_cast<uint64_t>(static_cast<uint32_t>(E.X)) << 32 | static_cast<uint32_t>(E.Y);
		const uint64_t W1 = static_cast<uint64_t>(static_cast<uint32_t>(E.Z)) << 32 | static_cast<uint64_t>(E.Kind) << 16 | static_cast<uint64_t>(E.Rotation) << 8 | E.Owner;
		const uint64_t W2 = static_cast<uint64_t>(E.Support) << 32 | E.Next;
		const uint64_t W3 = static_cast<uint64_t>(E.Generation) << 32 | E.Item;
		const uint64_t W4 = static_cast<uint64_t>(E.Count) << 32 | E.Progress;
		const uint64_t H =
			Mum(W0 ^ 0xa0761d6478bd642fULL, W1 ^ 0xe7037ed1a0b428dbULL) ^ Mum(W2 ^ 0x8ebc6af09c88c6e3ULL, W3 ^ 0x589965cc75374cc3ULL) ^ Mum(W4 ^ 0x1d8e4e27c47d124fULL, Id ^ 0xeb44accab455d165ULL);
		return Mum(H ^ 0x2d358dccaa6c78a5ULL, 0x8bb84b93962eacc9ULL);
	}

	struct FSlowMix
	{
		static uint64_t Hash(uint32_t Id, const Entity& E) { return HashEntity(Id, E); }
	};
	struct FFastMix
	{
		static uint64_t Hash(uint32_t Id, const Entity& E) { return HashEntityFast(Id, E); }
	};

	template <typename Mixer> uint64_t HashAll(const std::vector<Entity>& Entities)
	{
		uint64_t Sum = 0;
		for (uint32_t I = 0; I < Entities.size(); ++I)
		{
			Sum += Mixer::Hash(I, Entities[I]);
		}
		return Sum;
	}

	constexpr uint32_t BlockSize = 1024; // ids per block for the block-rehash variant

	// The ids that change in a checkpoint interval: either scattered at random, or in runs of 64 consecutive ids (a belt line built in one go)
	std::vector<uint32_t> MakeDirtyList(uint32_t N, uint32_t K, bool bRuns, Pcg& Rng)
	{
		std::vector<uint32_t> List;
		if (!bRuns)
		{
			std::vector<uint32_t> All(N);
			for (uint32_t I = 0; I < N; ++I)
			{
				All[I] = I;
			}
			for (uint32_t I = 0; I < K; ++I)
			{
				std::swap(All[I], All[I + Rng.Bounded(N - I)]);
			}
			List.assign(All.begin(), All.begin() + K);
		}
		else
		{
			const uint32_t Runs = N / 64;
			std::vector<uint32_t> Start(Runs);
			for (uint32_t I = 0; I < Runs; ++I)
			{
				Start[I] = I * 64;
			}
			for (uint32_t I = 0; I < K / 64 && I < Runs; ++I)
			{
				std::swap(Start[I], Start[I + Rng.Bounded(Runs - I)]);
			}
			for (uint32_t I = 0; I < K / 64 && I < Runs; ++I)
			{
				for (uint32_t Id = Start[I]; Id < Start[I] + 64; ++Id)
				{
					List.push_back(Id);
				}
			}
		}
		return List;
	}

	// One structure's change in the tick: what the simulation does anyway. Its cache miss belongs to the tick, so every variant is timed with it and the
	// time of doing only this is taken off, which leaves what the hash adds.
	inline void Touch(std::vector<Entity>& Entities, const std::vector<uint32_t>& List, size_t I)
	{
		if (I + 8 < List.size())
		{
			__builtin_prefetch(&Entities[List[I + 8]]);
		}
		Entities[List[I]].Progress += 1;
	}

	// The hash brought up to date for K structures that each changed R times in the interval:
	//   L0  at every change, in the tick: take the old hash off the sum and put the new one on (two hashes per change)
	//   L1  mark the structure dirty at the change; at the checkpoint collect the marks in id order and hash each dirty structure once (fetching ahead), against a cached hash
	//   L2  as L1 but with no cached hash: a block of 1,024 ids with any mark is hashed whole, from scratch, and replaces its share of the sum
	//   L3  L1 with the wide-multiply hash
	template <typename Mixer> double TimeL0(World& W, const std::vector<uint32_t>& List, uint32_t R, int Runs)
	{
		uint64_t Total = HashAll<Mixer>(W.Entities);
		const double Ms = Time(Runs, [&] {
			for (uint32_t Round = 0; Round < R; ++Round)
			{
				for (size_t I = 0; I < List.size(); ++I)
				{
					if (I + 8 < List.size())
					{
						__builtin_prefetch(&W.Entities[List[I + 8]]);
					}
					Entity& E = W.Entities[List[I]];
					Total -= Mixer::Hash(List[I], E);
					E.Progress += 1;
					Total += Mixer::Hash(List[I], E);
				}
			}
		});
		if (Total != HashAll<Mixer>(W.Entities))
		{
			std::printf("MISMATCH in L0\n");
		}
		return Ms;
	}

	template <typename Mixer> double TimeL1(World& W, const std::vector<uint32_t>& List, uint32_t R, int Runs)
	{
		const uint32_t N = static_cast<uint32_t>(W.Entities.size());
		std::vector<uint64_t> Cache(N), Bits((N + 63) / 64, 0);
		std::vector<uint32_t> Ids;
		Ids.reserve(N);
		uint64_t Total = 0;
		for (uint32_t I = 0; I < N; ++I)
		{
			Cache[I] = Mixer::Hash(I, W.Entities[I]);
			Total += Cache[I];
		}
		const double Ms = Time(Runs, [&] {
			for (uint32_t Round = 0; Round < R; ++Round)
			{
				for (size_t I = 0; I < List.size(); ++I)
				{
					Touch(W.Entities, List, I);
					Bits[List[I] >> 6] |= 1ULL << (List[I] & 63);
				}
			}
			Ids.clear();
			for (size_t Word = 0; Word < Bits.size(); ++Word)
			{
				uint64_t Set = Bits[Word];
				Bits[Word] = 0;
				while (Set)
				{
					Ids.push_back(static_cast<uint32_t>(Word * 64 + __builtin_ctzll(Set)));
					Set &= Set - 1;
				}
			}
			for (size_t I = 0; I < Ids.size(); ++I)
			{
				if (I + 8 < Ids.size())
				{
					__builtin_prefetch(&W.Entities[Ids[I + 8]]);
					__builtin_prefetch(&Cache[Ids[I + 8]]);
				}
				const uint32_t Id = Ids[I];
				const uint64_t H = Mixer::Hash(Id, W.Entities[Id]);
				Total += H - Cache[Id];
				Cache[Id] = H;
			}
		});
		if (Total != HashAll<Mixer>(W.Entities))
		{
			std::printf("MISMATCH in L1\n");
		}
		return Ms;
	}

	template <typename Mixer> double TimeL2(World& W, const std::vector<uint32_t>& List, uint32_t R, int Runs)
	{
		const uint32_t N = static_cast<uint32_t>(W.Entities.size());
		const uint32_t Blocks = (N + BlockSize - 1) / BlockSize;
		std::vector<uint64_t> BlockSum(Blocks, 0);
		std::vector<uint8_t> Marked(Blocks, 0);
		uint64_t Total = 0;
		for (uint32_t I = 0; I < N; ++I)
		{
			BlockSum[I / BlockSize] += Mixer::Hash(I, W.Entities[I]);
		}
		for (uint32_t B = 0; B < Blocks; ++B)
		{
			Total += BlockSum[B];
		}
		const double Ms = Time(Runs, [&] {
			for (uint32_t Round = 0; Round < R; ++Round)
			{
				for (size_t I = 0; I < List.size(); ++I)
				{
					Touch(W.Entities, List, I);
					Marked[List[I] / BlockSize] = 1;
				}
			}
			for (uint32_t B = 0; B < Blocks; ++B)
			{
				if (!Marked[B])
				{
					continue;
				}
				Marked[B] = 0;
				uint64_t Sum = 0;
				const uint32_t End = std::min(N, (B + 1) * BlockSize);
				for (uint32_t Id = B * BlockSize; Id < End; ++Id)
				{
					Sum += Mixer::Hash(Id, W.Entities[Id]);
				}
				Total += Sum - BlockSum[B];
				BlockSum[B] = Sum;
			}
		});
		if (Total != HashAll<Mixer>(W.Entities))
		{
			std::printf("MISMATCH in L2\n");
		}
		return Ms;
	}

	void HashLadder(World& W, int Runs)
	{
		const uint32_t N = static_cast<uint32_t>(W.Entities.size());
		std::printf("hash from scratch: %.1f ms with the 18-multiply mix, %.1f ms with the wide-multiply mix\n", Time(Runs, [&] { Sink = HashAll<FSlowMix>(W.Entities); }),
			Time(Runs, [&] { Sink = HashAll<FFastMix>(W.Entities); }));
		std::printf("hash overhead per checkpoint interval, ms (ns per dirty structure), K structures each changed R times:\n");
		std::printf("%9s %-9s %2s | %-18s | %-18s | %-18s | %-18s\n", "K dirty", "pattern", "R", "L0 delta per change", "L1 marks + cache", "L2 block rehash", "L3 = L1, wide mix");
		Pcg Rng;
		for (const uint32_t K : { 10000u, 100000u, 1000000u })
		{
			if (K > N)
			{
				continue;
			}
			for (const bool bRuns : { false, true })
			{
				const std::vector<uint32_t> List = MakeDirtyList(N, K, bRuns, Rng);
				const uint32_t Count = static_cast<uint32_t>(List.size());
				for (const uint32_t R : { 1u, 4u })
				{
					const double Touch0 = Time(Runs, [&] {
						for (uint32_t Round = 0; Round < R; ++Round)
						{
							for (size_t I = 0; I < List.size(); ++I)
							{
								Touch(W.Entities, List, I);
							}
						}
					});
					const double L0 = TimeL0<FSlowMix>(W, List, R, Runs) - Touch0;
					const double L1 = TimeL1<FSlowMix>(W, List, R, Runs) - Touch0;
					const double L2 = TimeL2<FSlowMix>(W, List, R, Runs) - Touch0;
					const double L3 = TimeL1<FFastMix>(W, List, R, Runs) - Touch0;
					auto Cell = [&](double Ms) {
						char Buffer[48];
						std::snprintf(Buffer, sizeof(Buffer), "%7.2f (%5.1f)", Ms, Ms * 1e6 / Count);
						return std::string(Buffer);
					};
					std::printf("%9u %-9s %2u | %-18s | %-18s | %-18s | %-18s\n", Count, bRuns ? "runs of 64" : "scattered", R, Cell(L0).c_str(), Cell(L1).c_str(), Cell(L2).c_str(), Cell(L3).c_str());
				}
			}
		}
	}
	std::vector<int> HashThreads = { 1, 2, 4, 8 };
	bool bParallelOnly = false;

	// A pool of worker threads that sleep between jobs, as an engine's task system has: they are created once, and a job only wakes them. Run(Parts, Body)
	// calls Body(Part, Parts) for every Part, the caller being Part 0 and the first Parts - 1 workers the others, and returns when all are done.
	class FWorkerPool
	{
	public:
		explicit FWorkerPool(int Workers)
		{
			for (int Index = 0; Index < Workers; ++Index)
			{
				Threads.emplace_back([this, Index] { Work(Index + 1); });
			}
		}

		~FWorkerPool()
		{
			{
				std::lock_guard<std::mutex> Lock(Mutex);
				bQuit = true;
			}
			Wake.notify_all();
			for (auto& Thread : Threads)
			{
				Thread.join();
			}
		}

		void Run(int Parts, const std::function<void(int, int)>& Body)
		{
			Parts = std::min(Parts, static_cast<int>(Threads.size()) + 1);
			if (Parts > 1)
			{
				{
					std::lock_guard<std::mutex> Lock(Mutex);
					Job = &Body;
					JobParts = Parts;
					Pending = Parts - 1;
					++Generation;
				}
				Wake.notify_all();
			}
			Body(0, Parts);
			if (Parts > 1)
			{
				std::unique_lock<std::mutex> Lock(Mutex);
				Done.wait(Lock, [this] { return Pending == 0; });
			}
		}

	private:
		void Work(int Part)
		{
			uint64_t Seen = 0;
			for (;;)
			{
				const std::function<void(int, int)>* Mine = nullptr;
				int Parts = 0;
				{
					std::unique_lock<std::mutex> Lock(Mutex);
					Wake.wait(Lock, [&] { return bQuit || Generation != Seen; });
					if (bQuit)
					{
						return;
					}
					Seen = Generation;
					Mine = Job;
					Parts = JobParts;
				}
				if (Part < Parts)
				{
					(*Mine)(Part, Parts);
					std::lock_guard<std::mutex> Lock(Mutex);
					if (--Pending == 0)
					{
						Done.notify_one();
					}
				}
			}
		}

		std::vector<std::thread> Threads;
		std::mutex Mutex;
		std::condition_variable Wake, Done;
		const std::function<void(int, int)>* Job = nullptr;
		int JobParts = 0;
		int Pending = 0;
		uint64_t Generation = 0;
		bool bQuit = false;
	};

	FWorkerPool* Pool = nullptr;

	void Parallel(int Parts, const std::function<void(int, int)>& Body)
	{
		if (Parts > 1 && Pool)
		{
			Pool->Run(Parts, Body);
		}
		else
		{
			Body(0, 1);
		}
	}

	template <typename Mixer> uint64_t HashAllParallel(const std::vector<Entity>& Entities, int Threads)
	{
		std::vector<uint64_t> Partial(Threads, 0);
		Parallel(Threads, [&](int Part, int Parts) {
			const size_t Begin = Entities.size() * Part / Parts, End = Entities.size() * (Part + 1) / Parts;
			uint64_t Sum = 0;
			for (size_t I = Begin; I < End; ++I)
			{
				Sum += Mixer::Hash(static_cast<uint32_t>(I), Entities[I]);
			}
			Partial[Part] = Sum;
		});
		uint64_t Total = 0;
		for (uint64_t Sum : Partial)
		{
			Total += Sum;
		}
		return Total;
	}

	// The checkpoint of L1 (marks and a cached hash), with the marks split by id range over Threads threads. Each thread collects the marks of its own range of
	// the bitset, hashes those structures with a prefetch against their cached hashes, and the partial sums are added. The sum does not depend on the split.
	template <typename Mixer> double TimeL1Parallel(World& W, const std::vector<uint32_t>& List, uint32_t R, int Runs, int Threads)
	{
		const uint32_t N = static_cast<uint32_t>(W.Entities.size());
		std::vector<uint64_t> Cache(N), Bits((N + 63) / 64, 0);
		uint64_t Total = 0;
		for (uint32_t I = 0; I < N; ++I)
		{
			Cache[I] = Mixer::Hash(I, W.Entities[I]);
			Total += Cache[I];
		}
		std::vector<uint64_t> Partial(Threads);
		std::vector<double> Times;
		for (int Run = 0; Run < Runs; ++Run)
		{
			// The tick's touch and mark of each change, not timed here
			for (uint32_t Round = 0; Round < R; ++Round)
			{
				for (size_t I = 0; I < List.size(); ++I)
				{
					Touch(W.Entities, List, I);
					Bits[List[I] >> 6] |= 1ULL << (List[I] & 63);
				}
			}
			const auto Start = Clock::now();
			Parallel(Threads, [&](int Part, int Parts) {
				const size_t Begin = Bits.size() * Part / Parts, End = Bits.size() * (Part + 1) / Parts;
				std::vector<uint32_t> Ids;
				for (size_t Word = Begin; Word < End; ++Word)
				{
					uint64_t Set = Bits[Word];
					Bits[Word] = 0;
					while (Set)
					{
						Ids.push_back(static_cast<uint32_t>(Word * 64 + __builtin_ctzll(Set)));
						Set &= Set - 1;
					}
				}
				uint64_t Sum = 0;
				for (size_t I = 0; I < Ids.size(); ++I)
				{
					if (I + 8 < Ids.size())
					{
						__builtin_prefetch(&W.Entities[Ids[I + 8]]);
						__builtin_prefetch(&Cache[Ids[I + 8]]);
					}
					const uint64_t H = Mixer::Hash(Ids[I], W.Entities[Ids[I]]);
					Sum += H - Cache[Ids[I]];
					Cache[Ids[I]] = H;
				}
				Partial[Part] = Sum;
			});
			for (uint64_t Sum : Partial)
			{
				Total += Sum;
			}
			Times.push_back(MsSince(Start));
		}
		const double Ms = Median(Times);
		if (Total != HashAll<Mixer>(W.Entities))
		{
			std::printf("MISMATCH in parallel L1 with %d threads\n", Threads);
		}
		return Ms;
	}

	void ParallelHashLadder(World& W, int Runs)
	{
		int MostThreads = 1;
		for (int T : HashThreads)
		{
			MostThreads = std::max(MostThreads, T);
		}
		FWorkerPool WorkerPool(MostThreads - 1);
		Pool = &WorkerPool;
		std::printf("hash from scratch, ms (speedup over 1 thread), by threads:\n");
		std::printf("%-22s", "");
		for (int T : HashThreads)
		{
			std::printf(" | %2d thread%s     ", T, T == 1 ? " " : "s");
		}
		std::printf("\n");
		auto Row = [&](const char* Name, auto&& Measure) {
			std::printf("%-22s", Name);
			double One = 0;
			for (int T : HashThreads)
			{
				const double Ms = Measure(T);
				One = One == 0 ? Ms : One;
				std::printf(" | %7.2f (%4.1fx)", Ms, One / Ms);
			}
			std::printf("\n");
		};
		Row("18-multiply mix", [&](int T) { return Time(Runs, [&] { Sink = HashAllParallel<FSlowMix>(W.Entities, T); }); });
		Row("wide-multiply mix", [&](int T) { return Time(Runs, [&] { Sink = HashAllParallel<FFastMix>(W.Entities, T); }); });

		std::printf("hash overhead per checkpoint (L1, marks and a cached hash), ms (speedup over 1 thread), K structures each changed R times:\n");
		Pcg Rng;
		for (const uint32_t K : { 100000u, 1000000u })
		{
			for (const bool bRuns : { false, true })
			{
				const std::vector<uint32_t> List = MakeDirtyList(static_cast<uint32_t>(W.Entities.size()), K, bRuns, Rng);
				const uint32_t R = 4;
				// The tick's touch and mark of each change, which the checkpoint does not include (and which stays on the tick's thread)
				std::vector<uint64_t> Bits((W.Entities.size() + 63) / 64, 0);
				const double TouchOnly = Time(Runs, [&] {
					for (uint32_t Round = 0; Round < R; ++Round)
					{
						for (size_t I = 0; I < List.size(); ++I)
						{
							Touch(W.Entities, List, I);
						}
					}
				});
				const double TouchAndMark = Time(Runs, [&] {
					for (uint32_t Round = 0; Round < R; ++Round)
					{
						for (size_t I = 0; I < List.size(); ++I)
						{
							Touch(W.Entities, List, I);
							Bits[List[I] >> 6] |= 1ULL << (List[I] & 63);
						}
					}
				});
				std::printf("%zu %s: the tick's touch of %u changes takes %.2f ms, with the mark of each %.2f ms (marking adds %.2f ms, on the tick's own thread)\n", List.size(),
					bRuns ? "runs" : "scattered", static_cast<unsigned>(R * List.size()), TouchOnly, TouchAndMark, TouchAndMark - TouchOnly);
				char Name[64];
				std::snprintf(Name, sizeof(Name), "%zu %s, slow", List.size(), bRuns ? "runs" : "scattered");
				Row(Name, [&](int T) { return TimeL1Parallel<FSlowMix>(W, List, R, Runs, T); });
				std::snprintf(Name, sizeof(Name), "%zu %s, wide", List.size(), bRuns ? "runs" : "scattered");
				Row(Name, [&](int T) { return TimeL1Parallel<FFastMix>(W, List, R, Runs, T); });
			}
		}
	}
} // namespace

int main(int Argc, char** Argv)
{
	uint32_t N = 1000000;
	int NoiseThreads = 0;
	int Runs = 5;
	for (int I = 1; I + 1 < Argc; I += 2)
	{
		if (!std::strcmp(Argv[I], "--entities"))
		{
			N = static_cast<uint32_t>(std::atoi(Argv[I + 1]));
		}
		else if (!std::strcmp(Argv[I], "--noise"))
		{
			NoiseThreads = std::atoi(Argv[I + 1]);
		}
		else if (!std::strcmp(Argv[I], "--runs"))
		{
			Runs = std::atoi(Argv[I + 1]);
		}
		else if (!std::strcmp(Argv[I], "--threads"))
		{
			// the thread counts of the parallel hash, such as 1,2,4,8
			HashThreads.clear();
			for (const char* C = Argv[I + 1]; *C;)
			{
				HashThreads.push_back(std::atoi(C));
				while (*C && *C != ',')
				{
					++C;
				}
				C += *C ? 1 : 0;
			}
		}
		else if (!std::strcmp(Argv[I], "--parallel-only"))
		{
			bParallelOnly = std::atoi(Argv[I + 1]) != 0;
		}
	}
	std::vector<std::thread> Noisy;
	for (int I = 0; I < NoiseThreads; ++I)
	{
		Noisy.emplace_back(Noise);
	}
	std::printf("entities=%u record=%zu bytes noise_threads=%d runs=%d\n", N, sizeof(Entity), NoiseThreads, Runs);

	// 1. Memory: the records, plus the spatial index (4 bytes per entity in chunk buckets plus 16 bytes of bucket header per 64 m chunk)
	const double RecordMiB = double(N) * sizeof(Entity) / (1024.0 * 1024.0);
	const double IndexMiB = (double(N) * 4 + double(65 * 65) * 16 * 4) / (1024.0 * 1024.0);
	std::printf("memory: records %.1f MiB, spatial index %.1f MiB, per-chunk hashes small, total %.1f MiB (%.0f bytes per structure)\n", RecordMiB, IndexMiB, RecordMiB + IndexMiB,
		(RecordMiB + IndexMiB) * 1024.0 * 1024.0 / N);

	for (const bool bShuffled : { false, true })
	{
		World W = MakeWorld(N, bShuffled);
		std::printf("\n== ids %s ==\n", bShuffled ? "shuffled (worst case for the cache)" : "in building order");
		if (bParallelOnly)
		{
			if (bShuffled)
			{
				ParallelHashLadder(W, Runs);
			}
			continue;
		}

		// 2. The active set: K structures updated in a tick, picked at random. ms per tick, and ns per structure
		for (const uint32_t K : { 1000u, 10000u, 50000u, 100000u, 250000u, 1000000u })
		{
			if (K > N)
			{
				continue;
			}
			std::vector<uint32_t> Active(K);
			Pcg Rng;
			for (uint32_t I = 0; I < K; ++I)
			{
				Active[I] = K == N ? I : Rng.Bounded(N);
			}
			uint32_t Tick = 0;
			const double Ms = Time(Runs, [&] {
				for (uint32_t I = 0; I < K; ++I)
				{
					StepBelt(W, Active[I], Tick);
				}
				++Tick;
			});
			std::printf("tick, %7u active structures: %8.3f ms  (%5.1f ns each)\n", K, Ms, Ms * 1e6 / K);
		}

		// 3. The hash: from scratch (on load and on a late join), and brought up to date after the changes of a checkpoint interval, in four ways
		HashLadder(W, Runs);
		if (bShuffled)
		{
			ParallelHashLadder(W, Runs);
		}

		// 4. Snapshot: write all records as bytes (the same fields, packed), then read them back and rebuild the chunk index
		{
			std::vector<uint8_t> Bytes;
			Bytes.reserve(size_t(N) * 40);
			const double Save = Time(Runs, [&] {
				Bytes.clear();
				auto Put = [&](const void* P, size_t Len) { Bytes.insert(Bytes.end(), static_cast<const uint8_t*>(P), static_cast<const uint8_t*>(P) + Len); };
				for (uint32_t I = 0; I < N; ++I)
				{
					const Entity& E = W.Entities[I];
					Put(&E.X, 12);
					Put(&E.Kind, 2);
					Put(&E.Rotation, 1);
					Put(&E.Owner, 1);
					Put(&E.Support, 4);
					Put(&E.Next, 4);
					Put(&E.Generation, 4);
					Put(&E.Item, 4);
					Put(&E.Count, 4);
					Put(&E.Progress, 4);
				}
			});
			std::vector<Entity> Loaded(N);
			std::vector<std::vector<uint32_t>> Chunks(65 * 65);
			const double Load = Time(Runs, [&] {
				for (auto& C : Chunks)
				{
					C.clear();
				}
				const uint8_t* P = Bytes.data();
				auto Get = [&](void* Out, size_t Len) {
					std::memcpy(Out, P, Len);
					P += Len;
				};
				for (uint32_t I = 0; I < N; ++I)
				{
					Entity& E = Loaded[I];
					Get(&E.X, 12);
					Get(&E.Kind, 2);
					Get(&E.Rotation, 1);
					Get(&E.Owner, 1);
					Get(&E.Support, 4);
					Get(&E.Next, 4);
					Get(&E.Generation, 4);
					Get(&E.Item, 4);
					Get(&E.Count, 4);
					Get(&E.Progress, 4);
					const uint32_t Cx = std::min<uint32_t>(64, static_cast<uint32_t>(E.X) / 640), Cy = std::min<uint32_t>(64, static_cast<uint32_t>(E.Y) / 640);
					Chunks[Cy * 65 + Cx].push_back(I);
				}
			});
			// 5. Validation: every support id valid, and the chain of supports reaches a start (bounded steps); the check a loaded snapshot gets
			uint32_t Bad = 0;
			const double Validate = Time(Runs, [&] {
				for (uint32_t I = 0; I < N; ++I)
				{
					const Entity& E = Loaded[I];
					if (E.Support != 0xffffffffu && E.Support >= N)
					{
						++Bad;
					}
					if (E.Next != 0xffffffffu && Loaded[E.Next].Support != I)
					{
						++Bad;
					}
				}
			});
			std::printf("snapshot: %.1f MiB raw; write %.1f ms, read + chunk index %.1f ms, validation %.1f ms (bad %u)\n", Bytes.size() / (1024.0 * 1024.0), Save, Load, Validate, Bad);
		}

		// 6. A placement command: test the box against the structures in its chunk (about N / chunks of them), then insert. 100 neighbors is a dense chunk.
		{
			const uint32_t Chunks = 65 * 65;
			std::vector<std::vector<uint32_t>> Index(Chunks);
			for (uint32_t I = 0; I < N; ++I)
			{
				const Entity& E = W.Entities[I];
				Index[std::min<uint32_t>(64, static_cast<uint32_t>(E.Y) / 640) * 65 + std::min<uint32_t>(64, static_cast<uint32_t>(E.X) / 640)].push_back(I);
			}
			size_t Biggest = 0;
			for (const auto& C : Index)
			{
				Biggest = std::max(Biggest, C.size());
			}
			Pcg Rng;
			const uint32_t Commands = 100000;
			uint32_t Overlaps = 0;
			const double Ms = Time(Runs, [&] {
				for (uint32_t I = 0; I < Commands; ++I)
				{
					const int32_t X = Rng.Bounded(40000), Y = Rng.Bounded(40000);
					const auto& C = Index[std::min<uint32_t>(64, static_cast<uint32_t>(Y) / 640) * 65 + std::min<uint32_t>(64, static_cast<uint32_t>(X) / 640)];
					for (uint32_t Id : C)
					{
						const Entity& E = W.Entities[Id];
						if (E.X < X + 10 && E.X + 10 > X && E.Y < Y + 10 && E.Y + 10 > Y)
						{
							++Overlaps;
							break;
						}
					}
				}
			});
			std::printf("placement overlap test: %.2f us per command (average chunk %.0f structures, biggest %zu; overlaps %u)\n", Ms * 1000.0 / Commands, double(N) / Chunks, Biggest, Overlaps);
		}

		// 7. The removal check, worst case: a search that uses its whole budget of 10,000 pieces (the proposed cap). Each piece is read, its next piece
		// is read, and 4 neighbors are probed for other support (random reads stand in for the index lookups).
		{
			const uint32_t Budget = 10000;
			Pcg Rng;
			const uint32_t Searches = 100;
			uint64_t Visited = 0;
			const double Ms = Time(Runs, [&] {
				for (uint32_t S = 0; S < Searches; ++S)
				{
					uint32_t Id = Rng.Bounded(N);
					for (uint32_t Piece = 0; Piece < Budget; ++Piece)
					{
						const Entity& E = W.Entities[Id];
						Id = E.Next != 0xffffffffu ? E.Next : Rng.Bounded(N);
						for (int P = 0; P < 4; ++P)
						{
							Visited += W.Entities[Rng.Bounded(N)].Support != 0xffffffffu;
						}
					}
				}
			});
			std::printf("removal search, full %u-piece budget: %.2f ms per search (%.0f ns per piece)\n", Budget, Ms / Searches, Ms * 1e6 / (double(Searches) * Budget));
			Sink = Visited;
		}
	}

	bStopNoise = true;
	for (auto& T : Noisy)
	{
		T.join();
	}
	return 0;
}
