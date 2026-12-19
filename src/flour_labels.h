#pragma once
#include "envi.h"

namespace hsi {
enum class LabelFormat { Name, BagAndName, BagOnly };

struct FlourLabel { const wchar_t* bag; const wchar_t* brand; const wchar_t* kind; };

// weighing_and_labels.docx, section 2 (bag labels and check flour).
// The kind is the table slot; it does not infer the delivered flour's protein grade.
inline const std::vector<FlourLabel>& flourLabels() {
    static const std::vector<FlourLabel> labels={
        {L"01H",L"金龙鱼",L"高筋"},
        {L"01M",L"金龙鱼",L"中筋"},
        {L"01L",L"金龙鱼",L"低筋"},
        {L"02H",L"福临门",L"高筋"},
        {L"02M",L"福临门",L"中筋"},
        {L"02L",L"福临门",L"低筋"},
        {L"03H",L"五得利",L"高筋"},
        {L"03M",L"五得利",L"中筋"},
        {L"03L",L"五得利",L"低筋"},
        {L"04H",L"新良",L"高筋"},
        {L"04M",L"新良",L"中筋"},
        {L"04L",L"新良",L"低筋"},
        {L"05H",L"展艺",L"高筋"},
        {L"05M",L"展艺",L"中筋"},
        {L"05L",L"展艺",L"低筋"},
        {L"06H",L"舒可曼",L"高筋"},
        {L"06M",L"舒可曼",L"中筋"},
        {L"06L",L"舒可曼",L"低筋"},
        {L"07H",L"王后",L"高筋"},
        {L"07M",L"王后",L"中筋"},
        {L"07L",L"王后",L"低筋"},
        {L"08H",L"金像",L"高筋"},
        {L"08M",L"金像",L"中筋"},
        {L"08L",L"金像",L"低筋"},
        {L"09H",L"北大荒",L"高筋"},
        {L"09M",L"北大荒",L"中筋"},
        {L"09L",L"北大荒",L"低筋"},
        {L"10H",L"河套",L"高筋"},
        {L"10M",L"河套",L"中筋"},
        {L"10L",L"白玉兰(河套槽位替补)",L"低筋"},
        {L"11H",L"发达",L"高筋"},
        {L"11M",L"发达",L"中筋"},
        {L"11L",L"发达",L"低筋"},
        {L"12H",L"金沙河",L"高筋"},
        {L"12M",L"金沙河",L"中筋"},
        {L"12L",L"金沙河",L"低筋"},
        {L"13H",L"陈克明",L"高筋"},
        {L"13M",L"陈克明",L"中筋"},
        {L"13L",L"陈克明",L"低筋"},
        {L"14H",L"百钻",L"高筋"},
        {L"14M",L"百钻",L"中筋"},
        {L"14L",L"百钻",L"低筋"},
        {L"15H",L"梨花",L"高筋"},
        {L"15M",L"梨花",L"中筋"},
        {L"15L",L"梨花",L"低筋"},
        {L"16H",L"品品好",L"高筋"},
        {L"16M",L"品品好",L"中筋"},
        {L"16L",L"品品好",L"低筋"},
        {L"17H",L"维良",L"高筋"},
        {L"17M",L"维良",L"中筋"},
        {L"17L",L"维良",L"低筋"},
        {L"18H",L"白燕",L"高筋"},
        {L"18M",L"想念(白燕槽位替补)",L"中筋"},
        {L"18L",L"白燕",L"低筋"},
        {L"19H",L"中裕",L"高筋"},
        {L"19M",L"中裕",L"中筋"},
        {L"19L",L"中裕",L"低筋"},
        {L"20H",L"雪健",L"高筋"},
        {L"20M",L"雪健",L"中筋"},
        {L"20L",L"雪健",L"低筋"},
        {L"K61",L"香满园 广式馒头专用小麦粉 1 kg",L"不限筋度"},
    };
    return labels;
}

inline const FlourLabel* findFlourLabel(const std::wstring& bag) {
    for(const auto& label:flourLabels())if(bag==label.bag)return &label;
    return nullptr;
}

inline std::wstring flourLabelText(const FlourLabel& label,LabelFormat format) {
    if(format==LabelFormat::BagOnly)return label.bag;
    const std::wstring name=std::wstring(label.brand)+label.kind;
    return format==LabelFormat::BagAndName?std::wstring(label.bag)+L" "+name:name;
}

inline bool matchesFlourLabel(const SampleInfo& sample) {
    const auto* label=findFlourLabel(sample.bag);
    return label && sample.brand==label->brand && sample.kind==label->kind;
}
}
