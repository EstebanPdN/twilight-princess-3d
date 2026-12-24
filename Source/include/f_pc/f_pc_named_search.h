#ifndef F_PC_NAMED_SEARCH_H_
#define F_PC_NAMED_SEARCH_H_

#include "f_pc/f_pc_manager.h"

// fpcM_Search for a judge that passes over every process whose name is not one
// of i_names, without an effect, and that neither creates nor deletes one: the
// same answer and the same effects. On the New 3DS only the processes of those
// names are judged, from a list kept in the order of the walk
// (f_pc_executor.cpp, logic.txt namesearch).
#if defined(DUSK_TARGET_3DS)
base_process_class* fpcEx_SearchNamed(fpcLyIt_JudgeFunc i_judgeFunc, void* i_data, const s16* i_names,
                                      int i_nameNum);

template <typename... Names>
inline base_process_class* fpcM_SearchNamed(fpcLyIt_JudgeFunc i_func, void* i_data, Names... i_names) {
    const s16 names[] = {s16(i_names)...};
    return fpcEx_SearchNamed(i_func, i_data, names, int(sizeof...(i_names)));
}
#else
template <typename... Names>
inline base_process_class* fpcM_SearchNamed(fpcLyIt_JudgeFunc i_func, void* i_data, Names...) {
    return fpcM_Search(i_func, i_data);
}
#endif

#endif
