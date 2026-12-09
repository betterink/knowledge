package ink.knowledge.lint

import com.pinterest.ktlint.cli.ruleset.core.api.RuleSetProviderV3
import com.pinterest.ktlint.rule.engine.core.api.RuleProvider
import com.pinterest.ktlint.rule.engine.core.api.RuleSetId

class KnowledgeRuleSetProvider : RuleSetProviderV3(RuleSetId(RULE_SET)) {
    override fun getRuleProviders(): Set<RuleProvider> =
        setOf(
            RuleProvider { NoForLoopRule() },
            RuleProvider { NoLocalVarRule() },
        )
}

internal const val RULE_SET = "knowledge"
