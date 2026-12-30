lightningBolt1Faded
{
	nopicmip
	novlcollapse
	cull none
	{
		map gfx/misc/lightning3new.tga
		blendfunc GL_SRC_ALPHA GL_ONE
		rgbgen wave sin 1 0.5 0 7.1
		alphagen entity
		tcmod scale 2 1
		tcMod scroll -5 0
	}
	{
		map gfx/misc/lightning3new.tga
		blendfunc GL_SRC_ALPHA GL_ONE
		rgbgen wave sin 1 0.8 0 8.1
		alphagen entity
		tcmod scale -1.3 -1
		tcMod scroll -7.2 0
	}
}

lightningBolt2Faded
{
	nopicmip
	novlcollapse
	cull none
	{
		map gfx/misc/lightning2.jpg
		blendfunc GL_SRC_ALPHA GL_ONE
		alphagen entity
		tcMod scale 1.5 1
		tcMod scroll -1.8 0
	}
	{
		map gfx/misc/lightning2.jpg
		blendfunc GL_SRC_ALPHA GL_ONE
		alphagen entity
		tcMod scale -1.5 -1
		tcMod scroll -4 0
	}
}

lightningBolt3Faded
{
	nopicmip
	novlcollapse
	cull none
	{
		map gfx/misc/lightning3.tga
		blendfunc GL_SRC_ALPHA GL_ONE
		rgbgen wave sin 1 0.5 0 7.1
		alphagen entity
		tcmod scale 2 1
		tcMod scroll -5 0
	}
	{
		map gfx/misc/lightning3.tga
		blendfunc GL_SRC_ALPHA GL_ONE
		rgbgen wave sin 1 0.8 0 8.1
		alphagen entity
		tcmod scale -1.3 -1
		tcMod scroll -7.2 0
	}
}

lightningBolt4Faded
{
	nopicmip
	novlcollapse
	cull disable
	{
		map gfx/misc/lightning4.tga
		blendfunc GL_SRC_ALPHA GL_ONE
		alphagen entity
		tcMod scale 4 1
		tcMod scroll -4 0
	}
}

lightningBolt5Faded
{
	nopicmip
	novlcollapse
	cull disable
	{
		map gfx/misc/lightning5.tga
		blendfunc GL_SRC_ALPHA GL_ONE
		rgbgen wave sin 1 0.1 0 3
		alphagen entity
	}
}

lightningBolt1Tinted
{
	nopicmip
	novlcollapse
	cull none
	{
		map gfx/misc/lightning3new@grey
		blendfunc GL_SRC_ALPHA GL_ONE
		rgbgen entity
		alphagen entity
		tcmod scale 2 1
		tcMod scroll -5 0
	}
	{
		map gfx/misc/lightning3new@grey
		blendfunc GL_SRC_ALPHA GL_ONE
		rgbgen entity
		alphagen entity
		tcmod scale -1.3 -1
		tcMod scroll -7.2 0
	}
}

lightningBolt2Tinted
{
	nopicmip
	novlcollapse
	cull none
	{
		map gfx/misc/lightning2@grey
		blendfunc GL_SRC_ALPHA GL_ONE
		rgbgen entity
		alphagen entity
		tcMod scale 1.5 1
		tcMod scroll -1.8 0
	}
	{
		map gfx/misc/lightning2@grey
		blendfunc GL_SRC_ALPHA GL_ONE
		rgbgen entity
		alphagen entity
		tcMod scale -1.5 -1
		tcMod scroll -4 0
	}
}

lightningBolt3Tinted
{
	nopicmip
	novlcollapse
	cull none
	{
		map gfx/misc/lightning3@grey
		blendfunc GL_SRC_ALPHA GL_ONE
		rgbgen entity
		alphagen entity
		tcmod scale 2 1
		tcMod scroll -5 0
	}
	{
		map gfx/misc/lightning3@grey
		blendfunc GL_SRC_ALPHA GL_ONE
		rgbgen entity
		alphagen entity
		tcmod scale -1.3 -1
		tcMod scroll -7.2 0
	}
}

lightningBolt4Tinted
{
	nopicmip
	novlcollapse
	cull disable
	{
		map gfx/misc/lightning4@grey
		blendfunc GL_SRC_ALPHA GL_ONE
		rgbgen entity
		alphagen entity
		tcMod scale 4 1
		tcMod scroll -4 0
	}
}

lightningBolt5Tinted
{
	nopicmip
	novlcollapse
	cull disable
	{
		map gfx/misc/lightning5@grey
		blendfunc GL_SRC_ALPHA GL_ONE
		rgbgen entity
		alphagen entity
	}
}

lightningBoltNewFaded
{
	nopicmip
	nomipmaps
	cull none
	{
		map gfx/misc/qz-osp/lightning0.tga
		alphagen entity
	blendfunc GL_SRC_ALPHA GL_ONE
		rgbgen wave sin 1 0.5 0 1.1
		tcmod scale  2 1
		tcMod scroll -5 0
	}
	{
		map gfx/misc/qz-osp/lightning0.tga
		alphagen entity
	blendfunc GL_SRC_ALPHA GL_ONE
		rgbgen wave sin 1 0.8 0 1.1
		tcmod scale  -1.3 -1
		tcMod scroll -7.2 0
	}
}

lightningBoltFaded
{
  nopicmip
  nomipmaps
  cull none
  {
    map gfx/misc/qz-osp/lightning1.tga
    alphagen entity
		blendfunc GL_SRC_ALPHA GL_ONE
		tcMod scale 1 1
		tcMod scroll -2.5 0
  }
  {
    map gfx/misc/qz-osp/lightning1.tga
    alphagen entity
		blendfunc GL_SRC_ALPHA GL_ONE
		tcMod scale -1 -1
		tcMod scroll -6 0
  }
}

lightningBoltNew2Faded
{
  nopicmip
  nomipmaps
  cull none
  {
    map gfx/misc/qz-osp/lightning2.tga
    alphagen entity
		blendfunc GL_SRC_ALPHA GL_ONE
		tcMod scale 1.5 1
		tcMod scroll -1.8 0
  }
  {
    map gfx/misc/qz-osp/lightning2.tga
    alphagen entity
		blendfunc GL_SRC_ALPHA GL_ONE
		tcMod scale -1.5 -1
		tcMod scroll -4 0
  }
}

lightningBoltNew3Faded
{
  nopicmip
  nomipmaps
  cull none
  {
    map gfx/misc/qz-osp/lightning3.tga
    alphagen entity
	blendfunc GL_SRC_ALPHA GL_ONE
		rgbgen wave sin 1 0.5 0 7.1
		tcMod scroll -5 0
  }
  {
    map gfx/misc/qz-osp/lightning3.tga
    alphagen entity
		blendfunc GL_SRC_ALPHA GL_ONE
		rgbgen wave sin 1 0.8 0 8.1
		tcMod scroll -7.2 0
  }
}

lightningBoltNew4Faded
{
	nopicmip
	cull disable
	{
		map gfx/misc/qz-osp/lightning4.tga
		alphagen entity
		blendfunc GL_SRC_ALPHA GL_ONE
		tcMod scale 4 1
		tcMod scroll -4 0
	}
}

lightningBoltNew5Faded
{
	nopicmip
	cull disable
	{
		map gfx/misc/qz-osp/lightning5.tga
		alphagen entity
		blendfunc GL_SRC_ALPHA GL_ONE
		rgbgen wave sin 1 0.1 0 3
	}
}

lightningBoltNew6Faded
{
  nopicmip
  nomipmaps
  cull none
    {
        map gfx/misc/qz-osp/lightning6.tga
        alphagen entity
        blendfunc GL_SRC_ALPHA GL_ONE
		rgbgen wave sin 1 0.1 0 3
  }
  {
        map gfx/misc/qz-osp/lightning6.tga
        alphagen entity
        blendfunc GL_SRC_ALPHA GL_ONE
		rgbgen wave sin 1 0.1 0 3
	}
}

lightningBoltNew7Faded
{
  nopicmip
  nomipmaps
  cull none
    {
		map gfx/misc/qz-osp/lightning7.tga
		alphagen entity
		blendfunc GL_SRC_ALPHA GL_ONE
		rgbgen wave sin 1 0.1 0 3
  }
  {
        map gfx/misc/qz-osp/lightning7.tga
        alphagen entity
        blendfunc GL_SRC_ALPHA GL_ONE
		rgbgen wave sin 1 0.1 0 3
	}
}

lightningBoltNewTinted
{
	nopicmip
	nomipmaps
	cull none
	{
		map gfx/misc/qz-osp/enm_lightning0.tga
		rgbgen entity
		alphagen entity
	blendfunc GL_SRC_ALPHA GL_ONE
		tcmod scale  2 1
		tcMod scroll -5 0
	}
	{
		map gfx/misc/qz-osp/enm_lightning0.tga
		rgbgen entity
		alphagen entity
	blendfunc GL_SRC_ALPHA GL_ONE
		tcmod scale  -1.3 -1
		tcMod scroll -7.2 0
	}
}

lightningBoltTinted
{
  nopicmip
  nomipmaps
  cull none
  {
    map gfx/misc/qz-osp/enm_lightning1.tga
    rgbgen entity
    alphagen entity
		blendfunc GL_SRC_ALPHA GL_ONE
		tcMod scale 1 1
		tcMod scroll -2.5 0
  }
  {
    map gfx/misc/qz-osp/enm_lightning1.tga
    rgbgen entity
    alphagen entity
		blendfunc GL_SRC_ALPHA GL_ONE
		tcMod scale -1 -1
		tcMod scroll -6 0
  }
}

lightningBoltNew2Tinted
{
  nopicmip
  nomipmaps
  cull none
  {
    map gfx/misc/qz-osp/enm_lightning2.tga
    rgbgen entity
    alphagen entity
		blendfunc GL_SRC_ALPHA GL_ONE
		tcMod scale 1.5 1
		tcMod scroll -1.8 0
  }
  {
    map gfx/misc/qz-osp/enm_lightning2.tga
    rgbgen entity
    alphagen entity
		blendfunc GL_SRC_ALPHA GL_ONE
		tcMod scale -1.5 -1
		tcMod scroll -4 0
  }
}

lightningBoltNew3Tinted
{
  nopicmip
  nomipmaps
  cull none
  {
    map gfx/misc/qz-osp/enm_lightning3.tga
    rgbgen entity
    alphagen entity
	blendfunc GL_SRC_ALPHA GL_ONE
		tcMod scroll -5 0
  }
  {
    map gfx/misc/qz-osp/enm_lightning3.tga
    rgbgen entity
    alphagen entity
		blendfunc GL_SRC_ALPHA GL_ONE
		tcMod scroll -7.2 0
  }
}

lightningBoltNew4Tinted
{
	nopicmip
	cull disable
	{
		map gfx/misc/qz-osp/enm_lightning4.tga
		rgbgen entity
		alphagen entity
		blendfunc GL_SRC_ALPHA GL_ONE
		tcMod scale 4 1
		tcMod scroll -4 0
	}
}

lightningBoltNew5Tinted
{
	nopicmip
	cull disable
	{
		map gfx/misc/qz-osp/enm_lightning5.tga
		rgbgen entity
		alphagen entity
		blendfunc GL_SRC_ALPHA GL_ONE
	}
}

lightningBoltNew6Tinted
{
  nopicmip
  nomipmaps
  cull none
    {
        map gfx/misc/qz-osp/enm_lightning6.tga
        rgbgen entity
        alphagen entity
        blendfunc GL_SRC_ALPHA GL_ONE
  }
  {
        map gfx/misc/qz-osp/enm_lightning6.tga
        rgbgen entity
        alphagen entity
        blendfunc GL_SRC_ALPHA GL_ONE
	}
}

lightningBoltNew7Tinted
{
  nopicmip
  nomipmaps
  cull none
    {
		map gfx/misc/qz-osp/enm_lightning7.tga
		rgbgen entity
		alphagen entity
		blendfunc GL_SRC_ALPHA GL_ONE
  }
  {
        map gfx/misc/qz-osp/enm_lightning7.tga
        rgbgen entity
        alphagen entity
        blendfunc GL_SRC_ALPHA GL_ONE
	}
}
