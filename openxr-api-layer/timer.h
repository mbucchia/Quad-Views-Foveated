// MIT License
//
// Copyright(c) 2022-2026 Matthieu Bucchianeri
//
// Permission is hereby granted, free of charge, to any person obtaining a copy
// of this softwareand associated documentation files(the "Software"), to deal
// in the Software without restriction, including without limitation the rights
// to use, copy, modify, merge, publish, distribute, sublicense, and /or sell
// copies of the Software, and to permit persons to whom the Software is
// furnished to do so, subject to the following conditions :
//
// The above copyright noticeand this permission notice shall be included in all
// copies or substantial portions of the Software.
//
// THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
// IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
// FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT.IN NO EVENT SHALL THE
// AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
// LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
// OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
// SOFTWARE.

#pragma once

namespace openxr_api_layer {

    class CpuTimer {
        using clock = std::chrono::high_resolution_clock;

      public:
        void start() {
            m_timeStart = clock::now();
        }

        void stop() {
            m_duration += clock::now() - m_timeStart;
        }

        uint64_t query() {
            const auto duration = std::chrono::duration_cast<std::chrono::microseconds>(m_duration);
            m_duration = clock::duration::zero();
            return duration.count();
        }

      private:
        clock::time_point m_timeStart;
        clock::duration m_duration{0};
    };

    // An asynchronous GPU timer. We use this rather than NVRHI's timer queries to measure the application's frame time
    // while avoiding any interference with the D3D contexts.
    class IGpuTimer {
      public:
        virtual ~IGpuTimer() = default;

        virtual void start() = 0;
        virtual void stop() = 0;

        virtual uint64_t query() = 0;
    };

    class D3D11GpuTimer : public IGpuTimer {
      public:
        // Returns nullptr if the queries cannot be created.
        static std::unique_ptr<IGpuTimer> Create(ID3D11Device* device) {
            auto timer = std::unique_ptr<D3D11GpuTimer>(new D3D11GpuTimer());
            device->GetImmediateContext(timer->m_context.GetAddressOf());

            D3D11_QUERY_DESC desc{};
            desc.Query = D3D11_QUERY_TIMESTAMP_DISJOINT;
            if (FAILED(device->CreateQuery(&desc, timer->m_disjoint.GetAddressOf()))) {
                return {};
            }
            desc.Query = D3D11_QUERY_TIMESTAMP;
            if (FAILED(device->CreateQuery(&desc, timer->m_timestampStart.GetAddressOf())) ||
                FAILED(device->CreateQuery(&desc, timer->m_timestampEnd.GetAddressOf()))) {
                return {};
            }
            return timer;
        }

        void start() override {
            m_context->Begin(m_disjoint.Get());
            m_context->End(m_timestampStart.Get());
        }

        void stop() override {
            m_context->End(m_timestampEnd.Get());
            m_context->End(m_disjoint.Get());
            // Otherwise the GPU might only see the end timestamp during the next frame.
            m_context->Flush();
            m_valid = true;
        }

        uint64_t query() override {
            if (!m_valid) {
                return 0;
            }
            m_valid = false;

            UINT64 start = 0, end = 0;
            D3D11_QUERY_DATA_TIMESTAMP_DISJOINT disjoint{};
            if (m_context->GetData(m_timestampStart.Get(), &start, sizeof(start), 0) != S_OK ||
                m_context->GetData(m_timestampEnd.Get(), &end, sizeof(end), 0) != S_OK ||
                m_context->GetData(m_disjoint.Get(), &disjoint, sizeof(disjoint), 0) != S_OK || disjoint.Disjoint ||
                !disjoint.Frequency || end < start) {
                return 0;
            }
            return static_cast<uint64_t>(((end - start) * 1e6) / disjoint.Frequency);
        }

      private:
        D3D11GpuTimer() = default;

        ComPtr<ID3D11DeviceContext> m_context;
        ComPtr<ID3D11Query> m_disjoint;
        ComPtr<ID3D11Query> m_timestampStart;
        ComPtr<ID3D11Query> m_timestampEnd;
        bool m_valid{false};
    };

    class D3D12GpuTimer : public IGpuTimer {
      public:
        // Returns nullptr if the resources cannot be created.
        static std::unique_ptr<IGpuTimer> Create(ID3D12Device* device, ID3D12CommandQueue* queue) {
            auto timer = std::unique_ptr<D3D12GpuTimer>(new D3D12GpuTimer());
            timer->m_queue = queue;

            // Timestamps are written by small command lists that we execute on the application's queue.
            const D3D12_COMMAND_LIST_TYPE type = queue->GetDesc().Type;
            for (uint32_t i = 0; i < 2; i++) {
                if (FAILED(device->CreateCommandAllocator(type,
                                                          IID_PPV_ARGS(timer->m_commandAllocator[i].GetAddressOf()))) ||
                    FAILED(device->CreateCommandList(0,
                                                     type,
                                                     timer->m_commandAllocator[i].Get(),
                                                     nullptr,
                                                     IID_PPV_ARGS(timer->m_commandList[i].GetAddressOf()))) ||
                    FAILED(timer->m_commandList[i]->Close())) {
                    return {};
                }
            }
            if (FAILED(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(timer->m_fence.GetAddressOf())))) {
                return {};
            }

            D3D12_QUERY_HEAP_DESC heapDesc{};
            heapDesc.Count = 2;
            heapDesc.Type = D3D12_QUERY_HEAP_TYPE_TIMESTAMP;
            if (FAILED(device->CreateQueryHeap(&heapDesc, IID_PPV_ARGS(timer->m_queryHeap.GetAddressOf())))) {
                return {};
            }

            D3D12_HEAP_PROPERTIES heapProperties{};
            heapProperties.Type = D3D12_HEAP_TYPE_READBACK;
            D3D12_RESOURCE_DESC readbackDesc{};
            readbackDesc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
            readbackDesc.Width = heapDesc.Count * sizeof(uint64_t);
            readbackDesc.Height = readbackDesc.DepthOrArraySize = readbackDesc.MipLevels = 1;
            readbackDesc.SampleDesc.Count = 1;
            readbackDesc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
            if (FAILED(device->CreateCommittedResource(&heapProperties,
                                                       D3D12_HEAP_FLAG_NONE,
                                                       &readbackDesc,
                                                       D3D12_RESOURCE_STATE_COPY_DEST,
                                                       nullptr,
                                                       IID_PPV_ARGS(timer->m_readbackBuffer.GetAddressOf())))) {
                return {};
            }

            return timer;
        }

        ~D3D12GpuTimer() override {
            // Our command lists must not be released while the GPU is using them.
            stop();
            if (m_fence && m_fence->GetCompletedValue() < m_fenceValue) {
                const wil::unique_handle event(CreateEventW(nullptr, FALSE, FALSE, nullptr));
                if (event && SUCCEEDED(m_fence->SetEventOnCompletion(m_fenceValue, event.get()))) {
                    WaitForSingleObject(event.get(), 1000);
                }
            }
        }

        void start() override {
            // The GPU might still be using our command allocators. Skip this frame rather than resetting them.
            m_isRecording = m_fence->GetCompletedValue() >= m_fenceValue && record(0, false);
        }

        void stop() override {
            if (!m_isRecording) {
                return;
            }
            m_isRecording = false;
            const bool recorded = record(1, true);
            // Always signal, since start() executed a command list.
            m_valid = SUCCEEDED(m_queue->Signal(m_fence.Get(), ++m_fenceValue)) && recorded;
        }

        uint64_t query() override {
            if (!m_valid) {
                return 0;
            }
            m_valid = false;

            uint64_t frequency = 0;
            if (m_fence->GetCompletedValue() < m_fenceValue || FAILED(m_queue->GetTimestampFrequency(&frequency)) ||
                !frequency) {
                return 0;
            }

            uint64_t duration = 0;
            uint64_t* timestamps = nullptr;
            const D3D12_RANGE readRange{0, 2 * sizeof(uint64_t)};
            if (SUCCEEDED(m_readbackBuffer->Map(0, &readRange, reinterpret_cast<void**>(&timestamps)))) {
                if (timestamps[1] >= timestamps[0]) {
                    duration = ((timestamps[1] - timestamps[0]) * 1'000'000) / frequency;
                }
                const D3D12_RANGE writtenRange{0, 0};
                m_readbackBuffer->Unmap(0, &writtenRange);
            }
            return duration;
        }

      private:
        D3D12GpuTimer() = default;

        // Writes one timestamp, and resolves both timestamps into the readback buffer if requested.
        bool record(uint32_t index, bool resolve) {
            if (FAILED(m_commandAllocator[index]->Reset()) ||
                FAILED(m_commandList[index]->Reset(m_commandAllocator[index].Get(), nullptr))) {
                return false;
            }
            m_commandList[index]->EndQuery(m_queryHeap.Get(), D3D12_QUERY_TYPE_TIMESTAMP, index);
            if (resolve) {
                m_commandList[index]->ResolveQueryData(
                    m_queryHeap.Get(), D3D12_QUERY_TYPE_TIMESTAMP, 0, 2, m_readbackBuffer.Get(), 0);
            }
            if (FAILED(m_commandList[index]->Close())) {
                return false;
            }
            ID3D12CommandList* const lists[] = {m_commandList[index].Get()};
            m_queue->ExecuteCommandLists(1, lists);
            return true;
        }

        ComPtr<ID3D12CommandQueue> m_queue;
        ComPtr<ID3D12CommandAllocator> m_commandAllocator[2];
        ComPtr<ID3D12GraphicsCommandList> m_commandList[2];
        ComPtr<ID3D12Fence> m_fence;
        uint64_t m_fenceValue{0};
        ComPtr<ID3D12QueryHeap> m_queryHeap;
        ComPtr<ID3D12Resource> m_readbackBuffer;
        bool m_isRecording{false};
        bool m_valid{false};
    };

} // namespace openxr_api_layer
