// Typed StoryGraph record field visitors for NpcRecord, ItemRecord, DialogInstance,
// FocusRecord, and MenuDefinitions::MenuItem. Kept in rpg (common/world/records/)
// with zero build-time dependency on common/daedalus/classes.cpp.
// Included inside an anonymous namespace after the five record types are defined.

constexpr std::string_view recordPrefix(NpcRecord*) { return "C_NPC."; }
template<class F> void recordFields(NpcRecord*, F visit) {
  visit.template operator()<&NpcRecord::id>("ID");
  visit.template operator()<&NpcRecord::name>("NAME");
  visit.template operator()<&NpcRecord::slot>("SLOT");
  visit.template operator()<&NpcRecord::type>("NPCTYPE");
  visit.template operator()<&NpcRecord::flags>("FLAGS");
  visit.template operator()<&NpcRecord::attribute>("ATTRIBUTE");
  visit.template operator()<&NpcRecord::protection>("PROTECTION");
  visit.template operator()<&NpcRecord::damage>("DAMAGE");
  visit.template operator()<&NpcRecord::damage_type>("DAMAGETYPE");
  visit.template operator()<&NpcRecord::guild>("GUILD");
  visit.template operator()<&NpcRecord::level>("LEVEL");
  visit.template operator()<&NpcRecord::mission>("MISSION");
  visit.template operator()<&NpcRecord::fight_tactic>("FIGHT_TACTIC");
  visit.template operator()<&NpcRecord::weapon>("WEAPON");
  visit.template operator()<&NpcRecord::voice>("VOICE");
  visit.template operator()<&NpcRecord::voice_pitch>("VOICEPITCH");
  visit.template operator()<&NpcRecord::body_mass>("BODYMASS");
  visit.template operator()<&NpcRecord::daily_routine>("DAILY_ROUTINE");
  visit.template operator()<&NpcRecord::start_aistate>("START_AISTATE");
  visit.template operator()<&NpcRecord::spawnpoint>("SPAWNPOINT");
  visit.template operator()<&NpcRecord::spawn_delay>("SPAWNDELAY");
  visit.template operator()<&NpcRecord::senses>("SENSES");
  visit.template operator()<&NpcRecord::senses_range>("SENSES_RANGE");
  visit.template operator()<&NpcRecord::aivar>("AIVAR");
  visit.template operator()<&NpcRecord::wp>("WP");
  visit.template operator()<&NpcRecord::exp>("EXP");
  visit.template operator()<&NpcRecord::exp_next>("EXP_NEXT");
  visit.template operator()<&NpcRecord::lp>("LP");
  visit.template operator()<&NpcRecord::hitchance>("HITCHANCE");
  visit.template operator()<&NpcRecord::bodystate_interruptable_override>("BODYSTATEINTERRUPTABLEOVERRIDE");
  visit.template operator()<&NpcRecord::no_focus>("NOFOCUS");
  visit.template operator()<&NpcRecord::effect>("EFFECT");
}

constexpr std::string_view recordPrefix(ItemRecord*) { return "C_ITEM."; }
template<class F> void recordFields(ItemRecord*, F visit) {
  visit.template operator()<&ItemRecord::id>("ID");
  visit.template operator()<&ItemRecord::name>("NAME");
  visit.template operator()<&ItemRecord::name_id>("NAMEID");
  visit.template operator()<&ItemRecord::hp>("HP");
  visit.template operator()<&ItemRecord::hp_max>("HP_MAX");
  visit.template operator()<&ItemRecord::main_flag>("MAINFLAG");
  visit.template operator()<&ItemRecord::flags>("FLAGS");
  visit.template operator()<&ItemRecord::weight>("WEIGHT");
  visit.template operator()<&ItemRecord::value>("VALUE");
  visit.template operator()<&ItemRecord::damage_type>("DAMAGETYPE");
  visit.template operator()<&ItemRecord::damage_total>("DAMAGETOTAL");
  visit.template operator()<&ItemRecord::damage>("DAMAGE");
  visit.template operator()<&ItemRecord::wear>("WEAR");
  visit.template operator()<&ItemRecord::protection>("PROTECTION");
  visit.template operator()<&ItemRecord::nutrition>("NUTRITION");
  visit.template operator()<&ItemRecord::cond_atr>("COND_ATR");
  visit.template operator()<&ItemRecord::cond_value>("COND_VALUE");
  visit.template operator()<&ItemRecord::change_atr>("CHANGE_ATR");
  visit.template operator()<&ItemRecord::change_value>("CHANGE_VALUE");
  visit.template operator()<&ItemRecord::magic>("MAGIC");
  visit.template operator()<&ItemRecord::on_equip>("ON_EQUIP");
  visit.template operator()<&ItemRecord::on_unequip>("ON_UNEQUIP");
  visit.template operator()<&ItemRecord::on_state>("ON_STATE");
  visit.template operator()<&ItemRecord::owner>("OWNER");
  visit.template operator()<&ItemRecord::owner_guild>("OWNERGUILD");
  visit.template operator()<&ItemRecord::disguise_guild>("DISGUISEGUILD");
  visit.template operator()<&ItemRecord::visual>("VISUAL");
  visit.template operator()<&ItemRecord::visual_change>("VISUAL_CHANGE");
  visit.template operator()<&ItemRecord::visual_skin>("VISUAL_SKIN");
  visit.template operator()<&ItemRecord::scheme_name>("SCEMENAME");
  visit.template operator()<&ItemRecord::material>("MATERIAL");
  visit.template operator()<&ItemRecord::munition>("MUNITION");
  visit.template operator()<&ItemRecord::spell>("SPELL");
  visit.template operator()<&ItemRecord::range>("RANGE");
  visit.template operator()<&ItemRecord::mag_circle>("MAG_CIRCLE");
  visit.template operator()<&ItemRecord::description>("DESCRIPTION");
  visit.template operator()<&ItemRecord::text>("TEXT");
  visit.template operator()<&ItemRecord::count>("COUNT");
  visit.template operator()<&ItemRecord::inv_zbias>("INV_ZBIAS");
  visit.template operator()<&ItemRecord::inv_rot_x>("INV_ROTX");
  visit.template operator()<&ItemRecord::inv_rot_y>("INV_ROTY");
  visit.template operator()<&ItemRecord::inv_rot_z>("INV_ROTZ");
  visit.template operator()<&ItemRecord::inv_animate>("INV_ANIMATE");
  visit.template operator()<&ItemRecord::effect>("EFFECT");
}

constexpr std::string_view recordPrefix(daedalus::IInfo*) { return "C_INFO."; }
template<class F> void recordFields(daedalus::IInfo*, F visit) {
  visit.template operator()<&daedalus::IInfo::npc>("NPC");
  visit.template operator()<&daedalus::IInfo::nr>("NR");
  visit.template operator()<&daedalus::IInfo::important>("IMPORTANT");
  visit.template operator()<&daedalus::IInfo::condition>("CONDITION");
  visit.template operator()<&daedalus::IInfo::information>("INFORMATION");
  visit.template operator()<&daedalus::IInfo::description>("DESCRIPTION");
  visit.template operator()<&daedalus::IInfo::trade>("TRADE");
  visit.template operator()<&daedalus::IInfo::permanent>("PERMANENT");
}

constexpr std::string_view recordPrefix(FocusRecord*) { return "C_FOCUS."; }
template<class F> void recordFields(FocusRecord*, F visit) {
  visit.template operator()<&FocusRecord::npc_longrange>("NPC_LONGRANGE");
  visit.template operator()<&FocusRecord::npc_range1>("NPC_RANGE1");
  visit.template operator()<&FocusRecord::npc_range2>("NPC_RANGE2");
  visit.template operator()<&FocusRecord::npc_azi>("NPC_AZI");
  visit.template operator()<&FocusRecord::npc_elevdo>("NPC_ELEVDO");
  visit.template operator()<&FocusRecord::npc_elevup>("NPC_ELEVUP");
  visit.template operator()<&FocusRecord::npc_prio>("NPC_PRIO");
  visit.template operator()<&FocusRecord::item_range1>("ITEM_RANGE1");
  visit.template operator()<&FocusRecord::item_range2>("ITEM_RANGE2");
  visit.template operator()<&FocusRecord::item_azi>("ITEM_AZI");
  visit.template operator()<&FocusRecord::item_elevdo>("ITEM_ELEVDO");
  visit.template operator()<&FocusRecord::item_elevup>("ITEM_ELEVUP");
  visit.template operator()<&FocusRecord::item_prio>("ITEM_PRIO");
  visit.template operator()<&FocusRecord::mob_range1>("MOB_RANGE1");
  visit.template operator()<&FocusRecord::mob_range2>("MOB_RANGE2");
  visit.template operator()<&FocusRecord::mob_azi>("MOB_AZI");
  visit.template operator()<&FocusRecord::mob_elevdo>("MOB_ELEVDO");
  visit.template operator()<&FocusRecord::mob_elevup>("MOB_ELEVUP");
  visit.template operator()<&FocusRecord::mob_prio>("MOB_PRIO");
}

constexpr std::string_view recordPrefix(MenuDefinitions::MenuItem*) { return "C_MENU_ITEM."; }
template<class F> void recordFields(MenuDefinitions::MenuItem*, F visit) {
  visit.template operator()<&MenuDefinitions::MenuItem::fontname>("FONTNAME");
  visit.template operator()<&MenuDefinitions::MenuItem::text>("TEXT");
  visit.template operator()<&MenuDefinitions::MenuItem::backpic>("BACKPIC");
  visit.template operator()<&MenuDefinitions::MenuItem::alphamode>("ALPHAMODE");
  visit.template operator()<&MenuDefinitions::MenuItem::alpha>("ALPHA");
  visit.template operator()<&MenuDefinitions::MenuItem::type>("TYPE");
  visit.template operator()<&MenuDefinitions::MenuItem::on_sel_action>("ONSELACTION");
  visit.template operator()<&MenuDefinitions::MenuItem::on_sel_action_s>("ONSELACTION_S");
  visit.template operator()<&MenuDefinitions::MenuItem::on_chg_set_option>("ONCHGSETOPTION");
  visit.template operator()<&MenuDefinitions::MenuItem::on_chg_set_option_section>("ONCHGSETOPTIONSECTION");
  visit.template operator()<&MenuDefinitions::MenuItem::on_event_action>("ONEVENTACTION");
  visit.template operator()<&MenuDefinitions::MenuItem::pos_x>("POSX");
  visit.template operator()<&MenuDefinitions::MenuItem::pos_y>("POSY");
  visit.template operator()<&MenuDefinitions::MenuItem::dim_x>("DIMX");
  visit.template operator()<&MenuDefinitions::MenuItem::dim_y>("DIMY");
  visit.template operator()<&MenuDefinitions::MenuItem::size_start_scale>("SIZESTARTSCALE");
  visit.template operator()<&MenuDefinitions::MenuItem::flags>("FLAGS");
  visit.template operator()<&MenuDefinitions::MenuItem::open_delay_time>("OPENDELAYTIME");
  visit.template operator()<&MenuDefinitions::MenuItem::open_duration>("OPENDURATION");
  visit.template operator()<&MenuDefinitions::MenuItem::user_float>("USERFLOAT");
  visit.template operator()<&MenuDefinitions::MenuItem::user_string>("USERSTRING");
  visit.template operator()<&MenuDefinitions::MenuItem::frame_sizex>("FRAMESIZEX");
  visit.template operator()<&MenuDefinitions::MenuItem::frame_sizey>("FRAMESIZEY");
  visit.template operator()<&MenuDefinitions::MenuItem::frame_posx>("FRAMEPOSX");
  visit.template operator()<&MenuDefinitions::MenuItem::frame_posy>("FRAMEPOSY");
  visit.template operator()<&MenuDefinitions::MenuItem::hide_if_option_section_set>("HIDEIFOPTIONSECTIONSET");
  visit.template operator()<&MenuDefinitions::MenuItem::hide_if_option_set>("HIDEIFOPTIONSET");
  visit.template operator()<&MenuDefinitions::MenuItem::hide_on_value>("HIDEONVALUE");
}
