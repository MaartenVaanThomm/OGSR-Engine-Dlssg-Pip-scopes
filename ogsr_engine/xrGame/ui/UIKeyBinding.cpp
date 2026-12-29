#include "StdAfx.h"
#include "UIKeyBinding.h"
#include "UIXmlInit.h"
#include "xrUIXmlParser.h"
#include "UIEditKeyBind.h"
#include "UIScrollView.h"
#include "../xr_level_controller.h"
#include "../string_table.h"

CUIKeyBinding::CUIKeyBinding()
{
    for (int i = 0; i < (Core.Features.test(xrCore::Feature::remove_alt_keybinding) ? 2 : 3); i++)
        AttachChild(&m_header[i]);

    AttachChild(&m_frame);
}

void CUIKeyBinding::InitFromXml(CUIXml& xml_doc, LPCSTR path)
{
    CUIXmlInit::InitWindow(xml_doc, path, 0, this);
    string256 buf;
    m_scroll_wnd = xr_new<CUIScrollView>();
    m_scroll_wnd->SetAutoDelete(true);
    AttachChild(m_scroll_wnd);
    CUIXmlInit::InitScrollView(xml_doc, strconcat(sizeof(buf), buf, path, ":scroll_view"), 0, m_scroll_wnd);

    CUIXmlInit::InitFrameWindow(xml_doc, strconcat(sizeof(buf), buf, path, ":frame"), 0, &m_frame);
    CUIXmlInit::InitLabel(xml_doc, strconcat(sizeof(buf), buf, path, ":header_1"), 0, &m_header[0]);
    CUIXmlInit::InitLabel(xml_doc, strconcat(sizeof(buf), buf, path, ":header_2"), 0, &m_header[1]);
    if (!Core.Features.test(xrCore::Feature::remove_alt_keybinding))
        CUIXmlInit::InitLabel(xml_doc, strconcat(sizeof(buf), buf, path, ":header_3"), 0, &m_header[2]);

    FillUpList(xml_doc, path);
}

void CUIKeyBinding::FillUpList(CUIXml& xml_doc_ui, LPCSTR path_ui)
{
    string256 buf;
    CUIXml xml_doc;
    xml_doc.Init(CONFIG_PATH, UI_PATH, "ui_keybinding.xml");

    const auto addRow = [&](LPCSTR exe, LPCSTR label, bool localized)
    {
        auto* row = xr_new<CUIStatic>();
        CUIXmlInit::InitStatic(xml_doc_ui, strconcat(sizeof(buf), buf, path_ui, ":scroll_view:item_key"), 0, row);
        if (localized) row->SetTextST(label);
        else row->SetText(label);
        m_scroll_wnd->AddWindow(row, true);
        const int slots = Core.Features.test(xrCore::Feature::remove_alt_keybinding) ? 1 : 2;
        for (int col = 1; col <= slots; ++col)
        {
            auto* field = xr_new<CUIEditKeyBind>(col == 1);
            field->SetAutoDelete(true);
            field->Init(m_header[col].GetWndPos().x, 0, m_header[col].GetWidth()-3.f, row->GetWndSize().y);
            field->Register(exe, "key_binding");
            row->AttachChild(field);
        }
    };
    bool needSafe = !IsActionExist("safemode",xml_doc);
    bool needCant = !IsActionExist("canted_aim",xml_doc);
    const auto lang = CStringTable::GetLanguage();
    const bool polish = lang.c_str() && !_stricmp(lang.c_str(),"pol");
    int groupsCount = xml_doc.GetNodesNum("", 0, "group");

    for (int i = 0; i < groupsCount; i++)
    {
        // add group
        shared_str grp_name = xml_doc.ReadAttrib("group", i, "name");
        R_ASSERT(xr_strlen(grp_name));

        CUIStatic* pItem = xr_new<CUIStatic>();
        CUIXmlInit::InitStatic(xml_doc_ui, strconcat(sizeof(buf), buf, path_ui, ":scroll_view:item_group"), 0, pItem);
        pItem->SetTextST(grp_name.c_str());
        m_scroll_wnd->AddWindow(pItem, true);

        // add group items
        int commandsCount = xml_doc.GetNodesNum("group", i, "command");
        XML_NODE* tab_node = xml_doc.NavigateToNode("group", i);
        xml_doc.SetLocalRoot(tab_node);

        for (int j = 0; j < commandsCount; j++)
        {
            // first field of list item
            shared_str command_id = xml_doc.ReadAttrib("command", j, "id");

            shared_str exe = xml_doc.ReadAttrib("command", j, "exe");

#ifdef DEBUG
            if (kNOTBINDED == action_name_to_id(*exe))
            {
                Msg("action [%s] not exist. update data", exe.c_str());
                continue;
            }
#endif

            addRow(*exe,*command_id,true);
        }
        xml_doc.SetLocalRoot(xml_doc.GetRoot());
        if (!_stricmp(*grp_name,"kb_grp_weapons") || i+1 == groupsCount)
        {
            if (needSafe) addRow("safemode",polish ? "Opuszczanie broni" : "Lower weapon",false);
            if (needCant) addRow("canted_aim",polish ? "Celowanie boczne" : "Canted aim",false);
            needSafe = needCant = false;
        }
    }
#ifdef DEBUG
    CheckStructure(xml_doc);
#endif
}

#ifdef DEBUG
void CUIKeyBinding::CheckStructure(CUIXml& xml_doc)
{
    bool first = true;
    CUIStatic* pItem = false;

    for (int i = 0; true; i++)
    {
        LPCSTR action_name = actions[i].action_name;
        if (action_name)
        {
            if (!_stricmp(action_name,"safemode") || !_stricmp(action_name,"canted_aim") || IsActionExist(action_name, xml_doc))
                continue;
            else
            {
                if (first)
                {
                    pItem = xr_new<CUIStatic>();
                    pItem->SetWndPos(Fvector2().set(0, 0));
                    pItem->SetWndSize(Fvector2().set(m_scroll_wnd->GetWndSize().x, 20.0f));
                    pItem->SetText("NEXT ITEMS NOT DESCRIBED IN COMMAND DESC LIST");
                    m_scroll_wnd->AttachChild(pItem);
                    first = false;
                }

                pItem = xr_new<CUIStatic>();
                pItem->SetWndPos(Fvector2().set(0, 0));
                pItem->SetWndSize(Fvector2().set(m_scroll_wnd->GetWndSize().x, 20.0f));
                pItem->SetText(action_name);
                m_scroll_wnd->AttachChild(pItem);
            }
        }
        else
            break;
    }
}

#endif

bool CUIKeyBinding::IsActionExist(LPCSTR action, CUIXml& xml_doc)
{
    bool ret = false;
    int groupsCount = xml_doc.GetNodesNum("", 0, "group");

    for (int i = 0; i < groupsCount; i++)
    {
        // add group items
        int commandsCount = xml_doc.GetNodesNum("group", i, "command");
        XML_NODE* tab_node = xml_doc.NavigateToNode("group", i);
        xml_doc.SetLocalRoot(tab_node);

        for (int j = 0; j < commandsCount; j++)
        {
            // first field of list item
            shared_str command_id = xml_doc.ReadAttrib("command", j, "exe");
            if (0 == xr_strcmp(action, *command_id))
            {
                ret = true;
                break;
            }
        }
        xml_doc.SetLocalRoot(xml_doc.GetRoot());
        if (ret)
            break;
    }
    return ret;
}
