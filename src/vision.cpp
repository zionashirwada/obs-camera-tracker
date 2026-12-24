#include "vision.hpp"

#define ORT_API_MANUAL_INIT
#include <onnxruntime_cxx_api.h>

#include <cmath>
#include <filesystem>
#include <numeric>
#include <stdexcept>
#include <thread>

#ifdef _WIN32
#include <windows.h>
#include <d3d12.h>
#include <dxgi1_6.h>
#include <wrl/client.h>

#include <dml_provider_factory.h>
#else
#include <dlfcn.h>
#endif

namespace {

constexpr int detectorSize = 640;
constexpr int faceSize = 160;
constexpr int identitySize = 112;
constexpr float clearFace = 0.8f;
constexpr float mostTilt = 0.4f;
constexpr float mostTurn = 0.6f;
constexpr float leastStrength = 9;
constexpr int bodyLabel = 0;
constexpr int headLabel = 7;
constexpr int faceLabel = 16;
constexpr std::array<float, 10> identityLandmarks = {38.2946f, 51.6963f, 73.5318f, 51.5014f, 56.0252f,
						     71.7366f, 41.5493f, 92.3655f, 70.7299f, 92.2041f};

using ApiBase = const OrtApiBase *(ORT_API_CALL *)();

#ifdef _WIN32
void letObsGoFirst(bool on)
{
	SetThreadPriority(GetCurrentThread(), on ? THREAD_PRIORITY_BELOW_NORMAL : THREAD_PRIORITY_NORMAL);
}

void loadRuntime(const std::filesystem::path &folder)
{
	const DWORD search = LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS;
	LoadLibraryExW((folder / "DirectML.dll").c_str(), nullptr, search);
	const HMODULE library = LoadLibraryExW((folder / "onnxruntime.dll").c_str(), nullptr, search);
	const auto base = library ? reinterpret_cast<ApiBase>(GetProcAddress(library, "OrtGetApiBase")) : nullptr;
	if (!base)
		throw std::runtime_error("onnxruntime.dll could not be loaded, error " + std::to_string(GetLastError()));
	Ort::InitApi(base()->GetApi(ORT_API_VERSION));
}

void useGraphicsCard(Ort::SessionOptions &options, bool software)
{
	options.DisableMemPattern();
	options.SetExecutionMode(ORT_SEQUENTIAL);
	const OrtDmlApi *dml = nullptr;
	Ort::ThrowOnError(Ort::GetApi().GetExecutionProviderApi("DML", ORT_API_VERSION,
								reinterpret_cast<const void **>(&dml)));
	if (!software) {
		OrtDmlDeviceOptions choice{HighPerformance, Gpu};
		Ort::ThrowOnError(dml->SessionOptionsAppendExecutionProvider_DML2(options, &choice));
		return;
	}
	using Microsoft::WRL::ComPtr;
	const auto check = [](HRESULT result) {
		if (FAILED(result))
			throw std::runtime_error("no software graphics card");
	};
	ComPtr<IDXGIFactory4> factory;
	ComPtr<IDXGIAdapter> adapter;
	ComPtr<ID3D12Device> device;
	ComPtr<ID3D12CommandQueue> queue;
	ComPtr<IDMLDevice> dmlDevice;
	check(CreateDXGIFactory2(0, IID_PPV_ARGS(&factory)));
	check(factory->EnumWarpAdapter(IID_PPV_ARGS(&adapter)));
	check(D3D12CreateDevice(adapter.Get(), D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&device)));
	D3D12_COMMAND_QUEUE_DESC description{};
	check(device->CreateCommandQueue(&description, IID_PPV_ARGS(&queue)));
	const auto create = reinterpret_cast<decltype(&DMLCreateDevice)>(
		GetProcAddress(GetModuleHandleW(L"DirectML.dll"), "DMLCreateDevice"));
	check(create ? create(device.Get(), DML_CREATE_DEVICE_FLAG_NONE, IID_PPV_ARGS(&dmlDevice)) : E_FAIL);
	Ort::ThrowOnError(dml->SessionOptionsAppendExecutionProvider_DML1(options, dmlDevice.Get(), queue.Get()));
}
#else
void letObsGoFirst(bool) {}

void loadRuntime(const std::filesystem::path &folder)
{
	const auto name = folder / (std::filesystem::exists(folder / "libonnxruntime.dylib") ? "libonnxruntime.dylib"
											      : "libonnxruntime.so");
	void *library = dlopen(name.c_str(), RTLD_NOW | RTLD_LOCAL);
	const auto base = library ? reinterpret_cast<ApiBase>(dlsym(library, "OrtGetApiBase")) : nullptr;
	if (!base)
		throw std::runtime_error("onnxruntime could not be loaded");
	Ort::InitApi(base()->GetApi(ORT_API_VERSION));
}

void useGraphicsCard(Ort::SessionOptions &, bool)
{
	throw std::runtime_error("no graphics card support on this system");
}
#endif

struct Background {
	Background() { letObsGoFirst(true); }
	~Background() { letObsGoFirst(false); }
};

OrtCustomThreadHandle startHelper(void *, OrtThreadWorkerFn work, void *task)
{
	return reinterpret_cast<OrtCustomThreadHandle>(new std::thread([work, task] {
		const Background background;
		work(task);
	}));
}

void joinHelper(OrtCustomThreadHandle helper)
{
	const std::unique_ptr<std::thread> thread(
		reinterpret_cast<std::thread *>(const_cast<OrtCustomHandleType *>(helper)));
	thread->join();
}

struct Model {
	Ort::Session session;
	std::vector<std::string> names;
	std::vector<const char *> inputs, outputs;

	Model(Ort::Env &env, const std::filesystem::path &path, const Ort::SessionOptions &options)
		: session(env, path.c_str(), options)
	{
		Ort::AllocatorWithDefaultOptions allocator;
		names.reserve(session.GetInputCount() + session.GetOutputCount());
		for (size_t i = 0; i < session.GetInputCount(); i++)
			inputs.push_back(names.emplace_back(session.GetInputNameAllocated(i, allocator).get()).c_str());
		for (size_t i = 0; i < session.GetOutputCount(); i++)
			outputs.push_back(names.emplace_back(session.GetOutputNameAllocated(i, allocator).get()).c_str());
	}

	std::vector<Ort::Value> run(std::vector<float> &pixels, int width, int height)
	{
		const auto memory = Ort::MemoryInfo::CreateCpu(OrtArenaAllocator, OrtMemTypeDefault);
		const int64_t shape[4] = {1, 3, height, width};
		auto input = Ort::Value::CreateTensor<float>(memory, pixels.data(), pixels.size(), shape, 4);
		const Background background;
		return session.Run(Ort::RunOptions{nullptr}, inputs.data(), &input, 1, outputs.data(), outputs.size());
	}
};

Ort::SessionOptions options(int threads)
{
	Ort::SessionOptions result;
	result.SetIntraOpNumThreads(threads);
	result.SetInterOpNumThreads(1);
	result.SetCustomCreateThreadFn(startHelper);
	result.SetCustomJoinThreadFn(joinHelper);
	result.AddConfigEntry("session.intra_op.allow_spinning", "0");
	return result;
}

struct Scored {
	Box box;
	float score;
};

const Scored *best(const std::vector<Scored> &all, auto rank)
{
	const Scored *winner = nullptr;
	float highest = 0;
	for (const Scored &one : all) {
		const float value = rank(one);
		if (value > highest) {
			highest = value;
			winner = &one;
		}
	}
	return winner;
}

}

float similarity(const Identity &a, const Identity &b)
{
	return std::inner_product(a.begin(), a.end(), b.begin(), 0.f);
}

struct Vision::Models {
	Ort::Env env{ORT_LOGGING_LEVEL_ERROR, "camera-tracker"};
	std::unique_ptr<Model> detector, face, identity;
};

Vision::Vision(const std::string &name, Device device)
{
	const auto folder = std::filesystem::absolute(reinterpret_cast<const char8_t *>(name.c_str()));
	loadRuntime(folder);
	models = std::make_unique<Models>();

	Ort::SessionOptions detector = options(device == Device::Processor ? 4 : 1);
	if (device != Device::Processor)
		useGraphicsCard(detector, device == Device::SoftwareCard);
	models->detector = std::make_unique<Model>(models->env, folder / "people.onnx", detector);

	const Ort::SessionOptions processor = options(2);
	models->face = std::make_unique<Model>(models->env, folder / "face.onnx", processor);
	models->identity = std::make_unique<Model>(models->env, folder / "identity.onnx", processor);
}

Vision::~Vision() = default;

std::vector<Person> Vision::people(const Frame &frame)
{
	std::vector<float> pixels = shrink(frame, detectorSize, detectorSize);
	const auto result = models->detector->run(pixels, detectorSize, detectorSize);
	const float *row = result[0].GetTensorData<float>();
	const size_t count = result[0].GetTensorTypeAndShapeInfo().GetElementCount() / 6;

	std::vector<Scored> heads, faces, bodies;
	for (size_t i = 0; i < count; i++, row += 6) {
		const int label = static_cast<int>(std::lround(row[0]));
		const Scored found{{std::max(0.f, row[1]), std::max(0.f, row[2]), std::min(1.f, row[3]), std::min(1.f, row[4])},
				   row[5]};
		if (!(found.box.area() > 0))
			continue;
		if (label == headLabel && found.score > 0.2f)
			heads.push_back(found);
		else if (label == faceLabel && found.score > 0.3f)
			faces.push_back(found);
		else if (label == bodyLabel && found.score > 0.3f)
			bodies.push_back(found);
	}
	std::sort(heads.begin(), heads.end(), [](const Scored &a, const Scored &b) { return a.score > b.score; });

	std::vector<Person> people;
	for (const Scored &head : heads) {
		if (std::any_of(people.begin(), people.end(),
				[&](const Person &p) { return p.head.overlap(head.box) > 0.55f; }))
			continue;
		Person person{head.box, head.score, {}, {}};
		if (const Scored *face = best(faces, [&](const Scored &f) {
			    const float inside = head.box.shared(f.box) / f.box.area();
			    return inside > 0.6f ? inside * f.score : 0;
		    }))
			person.face = face->box;
		if (const Scored *body = best(bodies, [&](const Scored &b) {
			    const float inside = b.box.shared(head.box) / head.box.area();
			    const float gap = std::abs(b.box.top - head.box.top) / head.box.height();
			    return inside > 0.6f && gap < 0.8f ? inside * b.score * (1 - gap) : 0;
		    }))
			person.body = body->box;
		people.push_back(person);
	}
	return people;
}

std::optional<Identity> Vision::identity(const Frame &frame, const Box &head)
{
	const double size = 1.3 * std::max(head.width() * frame.width, head.height() * frame.height);
	const double scale = size / faceSize;
	const double left = head.centreX() * frame.width - size / 2;
	const double top = head.centreY() * frame.height - size / 2;
	std::vector<float> crop = warp(frame, {scale, 0, left, 0, scale, top}, faceSize, faceSize, false);
	const auto found = models->face->run(crop, faceSize, faceSize);

	float highest = clearFace;
	std::array<float, 10> landmarks{};
	for (int level = 0; level < 3; level++) {
		const int stride = 8 << level;
		const int columns = faceSize / stride;
		const float *kind = found[level].GetTensorData<float>();
		const float *object = found[level + 3].GetTensorData<float>();
		const float *points = found[level + 9].GetTensorData<float>();
		for (int i = 0; i < columns * columns; i++) {
			const float score = std::sqrt(std::clamp(kind[i], 0.f, 1.f) * std::clamp(object[i], 0.f, 1.f));
			if (score <= highest)
				continue;
			highest = score;
			for (int p = 0; p < 5; p++) {
				landmarks[p * 2] = static_cast<float>((points[i * 10 + p * 2] + i % columns) * stride * scale + left);
				landmarks[p * 2 + 1] =
					static_cast<float>((points[i * 10 + p * 2 + 1] + i / columns) * stride * scale + top);
			}
		}
	}
	if (highest <= clearFace)
		return {};

	const float eyesX = landmarks[2] - landmarks[0], eyesY = landmarks[3] - landmarks[1];
	const float eyes = std::hypot(eyesX, eyesY);
	const float drop = std::hypot((landmarks[6] + landmarks[8] - landmarks[0] - landmarks[2]) / 2,
				      (landmarks[7] + landmarks[9] - landmarks[1] - landmarks[3]) / 2);
	const float nose = ((landmarks[4] - landmarks[0]) * eyesX + (landmarks[5] - landmarks[1]) * eyesY) / (eyes * eyes);
	const float turn = std::max(std::abs(nose - 0.5f) * 2, 1 - eyes / drop);
	if (!(std::abs(std::atan2(eyesY, eyesX)) < mostTilt) || !(turn < mostTurn))
		return {};

	std::vector<float> aligned =
		warp(frame, align(identityLandmarks, landmarks), identitySize, identitySize, true);
	const auto result = models->identity->run(aligned, identitySize, identitySize);
	Identity identity;
	std::copy_n(result[0].GetTensorData<float>(), identity.size(), identity.begin());
	const float strength = std::sqrt(similarity(identity, identity));
	if (strength < leastStrength)
		return {};
	for (float &value : identity)
		value /= strength;
	return identity;
}
