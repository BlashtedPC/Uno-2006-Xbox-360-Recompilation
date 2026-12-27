package com.blashted.unorecomp.setup;
/** Pure predicates: process exit is a memory-reclamation optimization, never an entitlement or data operation. */
final class SetupRetirementPolicy {
    private SetupRetirementPolicy() {}
    static boolean canRetireSetup(String process,String ownPackage,long expectedEpoch,long actualEpoch,
            boolean noTasks,boolean noPendingHandoff,boolean currentGame,boolean noRepair,boolean cached) {
        return ownPackage!=null && ownPackage.equals(process) && expectedEpoch==actualEpoch
            && noTasks && noPendingHandoff && currentGame && noRepair && cached;
    }
    static boolean canRetireWorker(String process,String ownPackage,long expectedEpoch,long actualEpoch,boolean drained,boolean cached) {
        if(ownPackage==null || process==null || expectedEpoch!=actualEpoch || !drained || !cached)return false;
        return process.equals(ownPackage+":compile_one") || process.equals(ownPackage+":compile_two")
            || process.equals(ownPackage+":compile_three") || process.equals(ownPackage+":compile_four");
    }
}
