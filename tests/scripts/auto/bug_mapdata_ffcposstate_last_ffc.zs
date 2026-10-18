// mapdata->FFCPosState[] is 1-indexed like the other mapdata FFC arrays, but
// rejected the index of the last FFC.

#include "auto/test_runner.zs"

generic script bug_mapdata_ffcposstate_last_ffc
{
	void run()
	{
		Test::Init();

		mapdata md = Game->LoadMapData(1, 0x10);
		md->FFCData[1] = 1;
		Test::AssertEqual(SizeOfArray(md->FFCPosState), 1);
		md->FFCPosState[1] = 3;
		Test::AssertEqual(md->FFCPosState[1], 3);

		Test::End();
	}
}
