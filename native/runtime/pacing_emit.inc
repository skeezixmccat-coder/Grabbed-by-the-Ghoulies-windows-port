// Runtime-only capture configuration and one bounded receipt.
std::wstring g_pacing_path;
void ConfigurePacing(const wchar_t* report_path) {
    wchar_t mode[2]{};
    if (GetEnvironmentVariableW(L"GH_PACING_TRACE",mode,_countof(mode))!=1 || mode[0]!=L'1') return;
    LARGE_INTEGER f{};
    if (!report_path || !*report_path || !GetEnvironmentVariableW(L"GH_NO_FRAMES",nullptr,0) ||
        !QueryPerformanceFrequency(&f) || f.QuadPart<=0) {
        Log("pacing trace: disabled (requires native report path, GH_NO_FRAMES, and QPC)");
        return;
    }
    g_pacing_path=std::wstring(report_path)+L".pacing.tsv";
    pace::frequency=f.QuadPart;
    pace::enabled=true;
    Log("pacing trace: ready; F7 arms one 60 s sample from the owned gameplay window");
}
void FlushPacing(bool terminal=false) {
    const pace::Tick first=pace::start.load(std::memory_order_acquire);
    if (!first || (!terminal && pace::Qpc()<pace::end.load(std::memory_order_relaxed)) ||
        pace::finished.exchange(true,std::memory_order_acq_rel)) return;
    const pace::Tick end=pace::end.load(std::memory_order_relaxed), now=pace::Qpc();
    FILE* f=nullptr;
    // Do not overwrite a prior receipt. Use uniquely named native reports.
    if (_wfopen_s(&f,g_pacing_path.c_str(),L"wx") || !f) { Log("pacing trace: receipt not writable"); return; }
    char disk_buffer[65536]{};
    setvbuf(f,disk_buffer,_IOFBF,sizeof disk_buffer);
    fprintf(f,"# ghoulies-pacing-v1\tqpc_hz=%lld\tstart=%lld\tend=%lld\tcomplete=%u\n",
            pace::frequency,first,end,unsigned(now>=end));
    fprintf(f,"# Counts/order are per producer. A row already in progress when sampling closed may be absent.\n");
    fprintf(f,"# renderer depth/queue counts are since preceding flip; discard first renderer row as boundary partial.\n");
    fprintf(f,"# painted means completed distinct app WM_PAINT, not DWM/monitor scan-out.\n");
    fprintf(f,"# G: qpc delta_seconds; R: qpc epoch total work idle flip_wait enqueue eligible compact depth_ticks dropped queued\n");
    fprintf(f,"# A/F: qpc serial epoch queued worker fence post read lock_requested lock_acquired width height; P: qpc serial epoch begin\n");
    for(unsigned j=0,n=pace::guest.Published();j<n;++j){
        const auto& e=pace::guest.rows[j];fprintf(f,"G\t%lld\t%.9f",e.tick,e.delta_seconds);
        for(float v:e.view)fprintf(f,"\t%.6g",v); for(float v:e.player)fprintf(f,"\t%.6g",v); fputc('\n',f);
    }
    for(unsigned j=0,n=pace::render.Published();j<n;++j){
        const auto& e=pace::render.rows[j];
        fprintf(f,"R\t%lld\t%llu\t%lld\t%lld\t%lld\t%lld\t%lld\t%u\t%u\t%lld\t%u\t%u\n",e.tick,e.epoch,
                e.total,e.work,e.idle,e.flip_wait,e.enqueue,e.eligible,e.compact,e.depth_ticks,e.queue_drops,e.queued);
    }
    auto delivery=[&](char type,const pace::Samples<pace::Delivery>& channel){
        for(unsigned j=0,n=channel.Published();j<n;++j){
            const auto& e=channel.rows[j];const auto& v=e.transfer;
            fprintf(f,"%c\t%lld\t%llu\t%llu\t%lld\t%lld\t%lld\t%lld\t%lld\t%lld\t%lld\t%u\t%u\n",type,e.tick,e.serial,v.epoch,
                    v.queued,v.worker,v.fence,v.post,v.read,e.lock_requested,e.lock_acquired,e.width,e.height);
        }
    };
    delivery('A',pace::async_delivery);delivery('F',pace::fallback_delivery);
    for(unsigned j=0,n=pace::paint.Published();j<n;++j){
        const auto& e=pace::paint.rows[j];fprintf(f,"P\t%lld\t%llu\t%llu\t%lld\n",e.tick,e.key.serial,e.key.epoch,e.begin);
    }
    fprintf(f,"# D: qpc swap_begin epoch queued worker fence post width height fresh authored_content\n");
    for(unsigned j=0,n=pace::swaps.Published();j<n;++j){
        const auto& e=pace::swaps.rows[j];const auto& v=e.transfer;
        fprintf(f,"D\t%lld\t%lld\t%llu\t%lld\t%lld\t%lld\t%lld\t%u\t%u\t%u\t%llu\n",
                e.tick,e.begin,e.epoch,v.queued,v.worker,v.fence,v.post,e.width,e.height,unsigned(e.fresh),v.authored_content);
    }
    fprintf(f,"# direct counters fresh=%u repaint=%u readbacks=%u fallbacks=%u legacy=%u\n",
            direct::swaps.load(),direct::repaints.load(),direct::readbacks.load(),direct::soft_failures.load(),direct::legacy_frames.load());
    fprintf(f,"# GPU panel counters swaps_with_panel=%u tile_updates=%u disabled_errors=%u\n",
            direct::panel_presented.load(),direct::panel_updates.load(),direct::panel_failures.load());
    fprintf(f,"# overflow G=%u R=%u A=%u F=%u P=%u D=%u\n",
            pace::guest.overflow.load(),pace::render.overflow.load(),pace::async_delivery.overflow.load(),
            pace::fallback_delivery.overflow.load(),pace::paint.overflow.load(),pace::swaps.overflow.load());
    if (fclose(f)) Log("pacing trace: incomplete receipt write");
    else Log("pacing trace: wrote %s receipt",now>=end?"bounded":"partial");
}
